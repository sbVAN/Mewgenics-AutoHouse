#ifndef AH_TRANSACTION_H
#define AH_TRANSACTION_H

#include "ah_game_bridge.h"

typedef struct {
    ah_byte* room;
    uint64_t generation;
    unsigned size;
    ah_byte before[AH_CELLS];
    ah_byte after[AH_CELLS];
} AHRoomGridState;

typedef struct {
    int64_t cat_id;
    char orig_room[64];
    char target_room[64];
} AHCatMoveOp;

typedef struct {
    int active;
    int total;
    int done;
    int failed;
    int show_cull_after;
    void* scene;
    uint64_t scene_gen;
    AHCatMoveOp ops[AH_MAX_CATS];
} AHCatMoveQueue;

static struct {
    AHItem before_items[AH_MAX_ITEMS];
    AHItem after_items[AH_MAX_ITEMS];
    AHItem cur_items[AH_MAX_ITEMS];
    unsigned item_count;
    void* saved_scene;
    void* saved_inv;
    void* saved_ui;
    uint64_t saved_ui_gen;
    AHRoomGridState room_states[AH_MAX_ROOMS];
    unsigned room_count;
    uint64_t orig_piece_order[AH_MAX_ITEMS];
    unsigned orig_piece_count;
    int undo_furn_ready;
    int undo_cat_ready;
    int undo_cat_count;
    AHCatMoveOp undo_cat_ops[AH_MAX_CATS];
    int refresh_pending;
    int verify_pending; /* 1=apply, 2=undo */
    AHCatMoveQueue cat_queue;
} ah_tx = {0};

static inline int ah_same_item_placement(const AHItem* a, const AHItem* b) {
    return !strcmp(a->room, b->room) && !memcmp(a->placement, b->placement, 16);
}

static inline int ah_tx_capture_rooms(void* scene) {
    ah_byte* all[AH_MAX_ROOMS];
    unsigned n = 0;
    if (!ah_enum_rooms(scene, all, &n)) return 0;
    ah_tx.room_count = 0;
    for (unsigned i = 0; i < n; i++) {
        ah_byte* room = all[i];
        unsigned j = 0;
        while (j < ah_tx.room_count && ah_tx.room_states[j].room != room) j++;
        if (j < ah_tx.room_count) continue;
        if (ah_tx.room_count >= AH_MAX_ROOMS) return 0;
        AHRoomGridState* r = &ah_tx.room_states[ah_tx.room_count++];
        memset(r, 0, sizeof(*r));
        r->room = room;
        int dims[2] = {0};
        if (!ah_read_bytes(room + 0xf0, dims, 8) || dims[0] < 1 || dims[1] < 1 ||
            dims[0] > 64 || dims[1] > 64) return 0;
        r->size = (unsigned)(dims[0] * dims[1]);
        if (!ah_read_bytes(room - 8, &r->generation, 8) ||
            !ah_read_bytes(ah_ptr(room, 0xe8), r->before, r->size)) return 0;
    }
    return ah_tx.room_count > 0;
}

static inline int ah_tx_check_grids(int which, int save) {
    for (unsigned i = 0; i < ah_tx.room_count; i++) {
        AHRoomGridState* r = &ah_tx.room_states[i];
        uint64_t gen = 0;
        ah_byte grid[AH_CELLS];
        int dims[2] = {0};
        if (!ah_read_bytes(r->room - 8, &gen, 8) || gen != r->generation ||
            !ah_read_bytes(r->room + 0xf0, dims, 8) || dims[0] < 1 || dims[1] < 1 ||
            dims[0] > 64 || dims[1] > 64 || (unsigned)(dims[0] * dims[1]) != r->size ||
            !ah_read_bytes(ah_ptr(r->room, 0xe8), grid, r->size)) {
            return 0;
        }
        ah_byte* expected = which ? r->after : r->before;
        if (save) memcpy(expected, grid, r->size);
        else if (memcmp(expected, grid, r->size) != 0) return 0;
    }
    return 1;
}

static inline int ah_tx_items_unchanged(const AHItem* expected) {
    unsigned n = 0;
    void* inv = NULL;
    if (!ah_capture_items(ah_tx.cur_items, &n, &inv) ||
        n != ah_tx.item_count || inv != ah_tx.saved_inv) {
        return 0;
    }
    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        unsigned j = 0;
        while (j < n && ah_tx.cur_items[j].id != expected[i].id) j++;
        if (j == n || !ah_items_equal(&expected[i], &ah_tx.cur_items[j])) return 0;
    }
    return 1;
}

static inline int ah_tx_begin(void* ui) {
    ah_byte* live[AH_MAX_ITEMS];
    unsigned n = 0;
    void* scene = ah_ptr(ah_ptr(ui, 0x18), 8);
    if (ah_tx.refresh_pending || !scene) return 0;
    ah_tx.undo_furn_ready = 0;
    if (!ah_capture_items(ah_tx.before_items, &ah_tx.item_count, &ah_tx.saved_inv) ||
        !ah_enum_pieces(scene, live, &n) ||
        !ah_tx_capture_rooms(scene) ||
        !ah_read_bytes((ah_byte*)ui - 8, &ah_tx.saved_ui_gen, 8)) {
        return 0;
    }
    ah_tx.saved_ui = ui;
    ah_tx.saved_scene = scene;
    ah_tx.orig_piece_count = n;
    for (unsigned i = 0; i < n; i++) {
        if (!ah_read_bytes(ah_ptr(live[i], 0x2d8), &ah_tx.orig_piece_order[i], 8)) return 0;
    }
    memcpy(ah_tx.after_items, ah_tx.before_items, ah_tx.item_count * sizeof(AHItem));
    return 1;
}

static inline int ah_tx_restore(const AHItem* target) {
    ah_byte* live[AH_MAX_ITEMS];
    ah_byte* matches[AH_MAX_ITEMS] = {0};
    unsigned n = 0, total = 0;
    void* inv = NULL;
    if (!ah_capture_items(ah_tx.cur_items, &total, &inv) ||
        total != ah_tx.item_count || inv != ah_tx.saved_inv ||
        !ah_enum_pieces(ah_tx.saved_scene, live, &n)) {
        return 0;
    }
    ah_byte* entries[AH_MAX_ITEMS];
    for (unsigned i = 0; i < n; i++) entries[i] = (ah_byte*)ah_ptr(live[i], 0x2d8);

    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        AHItem* src = NULL;
        for (unsigned j = 0; j < total; j++) {
            if (ah_tx.cur_items[j].id == target[i].id) { src = &ah_tx.cur_items[j]; break; }
        }
        if (!src || src->entry != target[i].entry || src->variant != target[i].variant ||
            strcmp(src->name, target[i].name) != 0) {
            return 0;
        }
        for (unsigned j = 0; j < n; j++) {
            if (entries[j] == src->entry) {
                if (matches[i]) return 0;
                matches[i] = live[j];
            }
        }
        if (!!src->room[0] != !!matches[i]) return 0;
        if (src->room[0] && !ah_ptr(matches[i], 0x48)) return 0;
    }

    unsigned char changed[AH_MAX_ITEMS] = {0};
    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        AHItem* src = NULL;
        for (unsigned j = 0; j < total; j++) {
            if (ah_tx.cur_items[j].id == target[i].id) { src = &ah_tx.cur_items[j]; break; }
        }
        changed[i] = !ah_same_item_placement(src, &target[i]);
        if (target == ah_tx.before_items && (src->room[0] || target[i].room[0])) changed[i] = 1;
    }

    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        if (changed[i] && matches[i]) AH_FN(AHUpdateFn, AH_RVA_PIECE_UNPLACE)(matches[i]);
    }
    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        if (changed[i] && matches[i]) {
            matches[i][0x2b3] = 0;
            AH_FN(AHUpdateFn, AH_RVA_COMP_DESTROY)(matches[i]);
        }
    }
    for (unsigned i = 0; i < ah_tx.item_count; i++) {
        const AHItem* item = &target[i];
        AH_FN(void*(*)(void*, const char*, size_t), AH_RVA_NSTR_ASSIGN)(
            item->entry + 0x30, item->room, strlen(item->room));
        memcpy(item->entry + 0x50, item->placement, 20);
        if (!changed[i] && matches[i]) memcpy(matches[i] + 0x324, &item->placement[4], 4);
    }

    unsigned spawn_count = (target == ah_tx.before_items) ? ah_tx.orig_piece_count : ah_tx.item_count;
    for (unsigned at = 0; at < spawn_count; at++) {
        unsigned i = at;
        if (target == ah_tx.before_items) {
            i = 0;
            while (i < ah_tx.item_count && target[i].id != ah_tx.orig_piece_order[at]) i++;
            if (i == ah_tx.item_count) return 0;
        }
        if (!changed[i] || !target[i].room[0]) continue;
        void* entity = AH_FN(void*(*)(void*), AH_RVA_CREATE_ENTITY)(ah_tx.saved_scene);
        if (!entity) return 0;
        ah_byte* piece = AH_FN(ah_byte*(*)(void*, void*, const uint64_t*), AH_RVA_SPAWN_PIECE)(
            ah_tx.saved_scene, entity, &target[i].id);
        char rm[128];
        ah_byte* actual = (ah_byte*)ah_ptr(piece, 0x48);
        if (!actual || !ah_gstr(actual + 0x40, rm) || strcmp(rm, target[i].room) != 0) return 0;
    }
    for (unsigned i = 0; i < ah_tx.room_count; i++) {
        AH_FN(AHUpdateFn, AH_RVA_ROOM_REBUILD)(ah_tx.room_states[i].room);
        AH_FN(AHUpdateFn, AH_RVA_ROOM_STATS)(ah_tx.room_states[i].room);
    }
    return ah_tx_items_unchanged(target);
}

static inline int ah_tx_apply_furniture(void) {
    if (!ah_tx_items_unchanged(ah_tx.before_items) || !ah_tx_check_grids(0, 0)) return 0;
    ah_tx.undo_furn_ready = 0;
    if (!ah_tx_restore(ah_tx.after_items)) {
        ah_tx_restore(ah_tx.before_items);
        ah_tx.refresh_pending = 3;
        return 0;
    }
    if (!ah_tx_check_grids(1, 1)) return 0;
    ah_tx.refresh_pending = 3;
    ah_tx.verify_pending = 1;
    ah_tx.undo_furn_ready = 1;
    return 1;
}

static inline int ah_clean_all_poop(void* scene, int* out_cleaned) {
    if (out_cleaned) *out_cleaned = 0;
    ah_byte paused = 1;
    if (!scene || !ah_read_bytes((ah_byte*)scene + 0x4b0, &paused, 1) || paused) return 0;
    ah_byte* pieces[AH_MAX_ITEMS];
    unsigned n = 0;
    if (!ah_enum_pieces(scene, pieces, &n)) return 0;
    void* expected_vt = ah_base + AH_RVA_FURNITURE_VT;
    int cleaned = 0;
    for (unsigned i = 0; i < n; i++) {
        ah_byte* p = pieces[i];
        void* vt = NULL;
        if (!ah_read_bytes(p, &vt, 8) || vt != expected_vt) continue;
        ah_byte* entry = (ah_byte*)ah_ptr(p, 0x2d8);
        if (!entry) continue;
        char name[128] = {0};
        if (!ah_gstr(entry + 8, name) || strcmp(name, "poop") != 0) continue;
        AH_FN(void(__fastcall*)(void*), AH_RVA_POP_POOP)(p);
        if (ah_ptr(p, 0x2d8) != NULL) return 0;
        cleaned++;
    }
    ah_byte* all_rooms[AH_MAX_ROOMS];
    unsigned nr = 0;
    if (cleaned > 0 && ah_enum_rooms(scene, all_rooms, &nr)) {
        for (unsigned r = 0; r < nr; r++) {
            AH_FN(AHUpdateFn, AH_RVA_ROOM_REBUILD)(all_rooms[r]);
            AH_FN(AHUpdateFn, AH_RVA_ROOM_STATS)(all_rooms[r]);
        }
    }
    if (out_cleaned) *out_cleaned = cleaned;
    return 1;
}

static inline ah_byte* ah_find_live_room_by_name(void* scene, const char* name) {
    ah_byte* all[AH_MAX_ROOMS];
    unsigned n = 0;
    if (!ah_enum_rooms(scene, all, &n)) return NULL;
    for (unsigned i = 0; i < n; i++) {
        char rname[128] = {0};
        if (ah_gstr(all[i] + 0x40, rname) && strcmp(rname, name) == 0) return all[i];
    }
    return NULL;
}

static inline int ah_queue_cat_moves(void* scene, const AHHousePlan* plan, int show_cull_after) {
    AHLiveCat live[AH_MAX_CATS];
    int lcnt = ah_enum_live_cats(scene, live, AH_MAX_CATS);
    if (lcnt <= 0) return 0;

    memset(&ah_tx.cat_queue, 0, sizeof(ah_tx.cat_queue));
    ah_tx.cat_queue.scene = scene;
    ah_tx.cat_queue.scene_gen = ah_gen(scene);
    ah_tx.cat_queue.show_cull_after = show_cull_after;

    ah_tx.undo_cat_ready = 0;
    ah_tx.undo_cat_count = 0;

    for (int i = 0; i < plan->cat_count; i++) {
        int tr = plan->cat_target_room[i];
        if (tr < 0 || tr >= plan->room_count) continue;
        const char* target_name = plan->rooms[tr].name;
        int64_t cid = plan->cats[i].cat_id;
        for (int l = 0; l < lcnt; l++) {
            if (live[l].cat_id != cid) continue;
            if (strcmp(live[l].room_name, target_name) == 0) break;
            if (ah_tx.cat_queue.total < AH_MAX_CATS) {
                AHCatMoveOp* op = &ah_tx.cat_queue.ops[ah_tx.cat_queue.total++];
                op->cat_id = cid;
                ah_str_copy(op->orig_room, sizeof(op->orig_room), live[l].room_name);
                ah_str_copy(op->target_room, sizeof(op->target_room), target_name);
                if (live[l].room_name[0] && ah_tx.undo_cat_count < AH_MAX_CATS) {
                    ah_tx.undo_cat_ops[ah_tx.undo_cat_count++] = *op;
                }
            }
            break;
        }
    }
    if (ah_tx.cat_queue.total > 0) {
        ah_tx.cat_queue.active = 1;
        ah_tx.undo_cat_ready = (ah_tx.undo_cat_count > 0);
    }
    return 1;
}

static inline int ah_queue_undo_cat_moves(void* scene) {
    if (!ah_tx.undo_cat_ready || ah_tx.undo_cat_count <= 0) return 0;
    memset(&ah_tx.cat_queue, 0, sizeof(ah_tx.cat_queue));
    ah_tx.cat_queue.scene = scene;
    ah_tx.cat_queue.scene_gen = ah_gen(scene);
    ah_tx.cat_queue.show_cull_after = 0;
    for (int i = 0; i < ah_tx.undo_cat_count; i++) {
        AHCatMoveOp* op = &ah_tx.cat_queue.ops[ah_tx.cat_queue.total++];
        op->cat_id = ah_tx.undo_cat_ops[i].cat_id;
        ah_str_copy(op->orig_room, sizeof(op->orig_room), ah_tx.undo_cat_ops[i].target_room);
        ah_str_copy(op->target_room, sizeof(op->target_room), ah_tx.undo_cat_ops[i].orig_room);
    }
    ah_tx.cat_queue.active = 1;
    ah_tx.undo_cat_ready = 0;
    return 1;
}

/* Returns: 0 = idle, 1 = working, 2 = finished */
static inline int ah_step_cat_move_queue(void* scene) {
    if (!ah_tx.cat_queue.active) return 0;
    ah_byte paused = 1;
    if (!scene || scene != ah_tx.cat_queue.scene || ah_gen(scene) != ah_tx.cat_queue.scene_gen ||
        !ah_read_bytes((ah_byte*)scene + 0x4b0, &paused, 1) || paused) {
        ah_tx.cat_queue.active = 0;
        ah_tx.cat_queue.failed++;
        return 2;
    }

    AHLiveCat live[AH_MAX_CATS];
    int lcnt = ah_enum_live_cats(scene, live, AH_MAX_CATS);
    typedef void (__fastcall *NativeMoveFn)(void*, void*);
    NativeMoveFn native_move = AH_FN(NativeMoveFn, AH_RVA_HOUSE_MOVE);

    int budget = 8;
    while (ah_tx.cat_queue.done < ah_tx.cat_queue.total && budget-- > 0) {
        AHCatMoveOp* op = &ah_tx.cat_queue.ops[ah_tx.cat_queue.done++];
        void* cat_comp = NULL;
        for (int l = 0; l < lcnt; l++) {
            if (live[l].cat_id == op->cat_id) { cat_comp = live[l].component; break; }
        }
        void* target_room = ah_find_live_room_by_name(scene, op->target_room);
        if (!cat_comp || !target_room) {
            ah_tx.cat_queue.failed++;
            continue;
        }
        if (ah_ptr(cat_comp, 0xe8) == target_room) continue;
        native_move(target_room, cat_comp);
        if (ah_ptr(cat_comp, 0xe8) != target_room) ah_tx.cat_queue.failed++;
    }
    if (ah_tx.cat_queue.done >= ah_tx.cat_queue.total) {
        ah_tx.cat_queue.active = 0;
        return 2;
    }
    return 1;
}

static inline int ah_discard_live_cat(void* scene, int64_t cat_id) {
    ah_byte paused = 1;
    if (!scene || cat_id <= 0 ||
        !ah_read_bytes((ah_byte*)scene + 0x4b0, &paused, 1) || paused) {
        return 0;
    }
    AHLiveCat live[AH_MAX_CATS];
    int lcnt = ah_enum_live_cats(scene, live, AH_MAX_CATS);
    void* house_cat = NULL;
    for (int i = 0; i < lcnt; i++) {
        if (live[i].cat_id == cat_id) { house_cat = live[i].component; break; }
    }
    if (!house_cat) return 0;

    void* game = ah_ptr(ah_base, AH_RVA_GAME_PTR);
    void* cat_db = ah_ptr(game, 0x598);
    void* npc_mgr = ah_ptr(game, 0x5a8);
    if (!game || !cat_db || !npc_mgr) return 0;

    typedef void* (__fastcall *ResolveCatFn)(void*, int64_t);
    typedef void  (__fastcall *DonateCatFn)(void*, int, void*, int);
    typedef void  (__fastcall *RemoveCatFn)(void*);

    void* cat_data = AH_FN(ResolveCatFn, AH_RVA_RESOLVE_CAT)(cat_db, cat_id);
    if (!cat_data) return 0;

    AH_FN(DonateCatFn, AH_RVA_DONATE_CAT)(npc_mgr, 7, cat_data, 1);
    AH_FN(RemoveCatFn, AH_RVA_REMOVE_CAT)(house_cat);
    return 1;
}

#endif
