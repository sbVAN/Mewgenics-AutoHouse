#ifndef AH_GAME_BRIDGE_H
#define AH_GAME_BRIDGE_H

#include "ah_types.h"
#include "ah_furniture_solver.h"
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char ah_byte;
typedef void (*AHUpdateFn)(void*);
typedef int (*AHInstallFn)(UINT_PTR, int, void*, void**, int, const char*);
typedef void (*AHLogFn)(const char*, const char*, ...);

typedef struct {
    char data[16];
    uint64_t size;
    uint64_t capacity;
} AHGameString;

/* Verified RVAs on Mewgenics 1.1.21239 (4127cd6a...) */
#define AH_RVA_UPDATE         0x1a5ab0u
#define AH_RVA_INPUT          0xc36110u
#define AH_RVA_HIT            0x97f0e0u
#define AH_RVA_HOVER          0x1a0880u
#define AH_RVA_HOUSE_MOVE     0x2e88d0u
#define AH_RVA_POP_POOP       0x2ef9d0u
#define AH_RVA_GAME_PTR       0x13dac30u
#define AH_RVA_RESOLVE_CAT    0xd7220u
#define AH_RVA_DONATE_CAT     0x1c1650u
#define AH_RVA_REMOVE_CAT     0x1ff2e0u
#define AH_RVA_FURNITURE_VT   0xee6858u
#define AH_RVA_HOUSECAT_VT    0xefd038u
#define AH_RVA_INVENTORY_PTR  0x13da9a0u
#define AH_RVA_DATAMGR_PTR    0x13c79d0u
#define AH_RVA_LOC_TABLE      0x13c5530u
#define AH_RVA_DICT_LOOKUP    0x942da0u
#define AH_RVA_LOAD_ASSET     0x1b0cb0u
#define AH_RVA_SHAPE_LOOKUP   0x1b09c0u
#define AH_RVA_PIECE_CELL     0x2ef3a0u
#define AH_RVA_PIECE_UNPLACE  0x2eeef0u
#define AH_RVA_COMP_DESTROY   0x94eba0u
#define AH_RVA_CREATE_ENTITY  0x96b3e0u
#define AH_RVA_SPAWN_PIECE    0x1aca10u
#define AH_RVA_ROOM_REBUILD   0x2ea270u
#define AH_RVA_ROOM_STATS     0x2eac20u
#define AH_RVA_REBUILD_DRAWER 0x1a6680u
#define AH_RVA_SPAWN_SWF      0x5a3d0u
#define AH_RVA_FIND_CHILD     0x99a0e0u
#define AH_RVA_SET_TEXT       0x98e8a0u
#define AH_RVA_NSTR_ASSIGN    0x520d0u
#define AH_RVA_WSTR_ASSIGN    0x5b150u
#define AH_RVA_WSTR_DESTROY   0x52290u
#define AH_RVA_LOC_LOOKUP     0x962430u
#define AH_RVA_CLIP_MATRIX    0x9b1880u
#define AH_RVA_LOCAL_TO_WORLD 0x9b4f60u
#define AH_RVA_CAM_MOUSE      0x9796d0u
#define AH_RVA_WORLD_TO_LOCAL 0x97b130u
#define AH_RVA_RENDERER_CLIP  0x97af30u
#define AH_RVA_SET_COLOR_XFRM 0x9bf090u
#define AH_RVA_GET_AUDIO      0x4a300u
#define AH_RVA_AUDIO_PLAY     0x95b770u

static ah_byte* ah_base = NULL;
static AHUpdateFn ah_orig_update = NULL;
static AHInstallFn ah_install_hook = NULL;
static AHLogFn ah_log = NULL;
static HMODULE ah_own_module = NULL;
static wchar_t ah_mod_root[MAX_PATH];
static LONG ah_initialized = 0;

#define AH_FN(type, rva) ((type)(ah_base + (rva)))

static inline void ah_log_msg(const char* msg) {
    if (ah_log) ah_log("AutoHouse", "%s", msg);
}

static inline int ah_read_bytes(const void* p, void* out, size_t n) {
    SIZE_T got = 0;
    return p && ReadProcessMemory(GetCurrentProcess(), p, out, n, &got) && got == n;
}

static inline void* ah_ptr(const void* p, size_t off) {
    void* res = NULL;
    if (p) ah_read_bytes((const ah_byte*)p + off, &res, sizeof(res));
    return res;
}

static inline int ah_int32(const void* p, size_t off) {
    int32_t v = 0;
    if (p) ah_read_bytes((const ah_byte*)p + off, &v, 4);
    return (int)v;
}

static inline double ah_f64(const void* p, size_t off) {
    double v = 0.0;
    if (p) ah_read_bytes((const ah_byte*)p + off, &v, 8);
    return v;
}

static inline uint64_t ah_gen(const void* p) {
    uint64_t g = 0;
    if (p) ah_read_bytes((const ah_byte*)p - 8, &g, 8);
    return g;
}

static inline int ah_gstr(const ah_byte* s, char out[128]) {
    uint64_t len = 0, cap = 0;
    if (!s || !ah_read_bytes(s + 16, &len, 8) || !ah_read_bytes(s + 24, &cap, 8) ||
        len >= 128 || cap < len) {
        return 0;
    }
    const void* data = cap > 15 ? ah_ptr(s, 0) : s;
    if (len && !ah_read_bytes(data, out, (size_t)len)) return 0;
    out[len] = 0;
    return strlen(out) == len;
}

static inline int ah_is_normal_room_name(const char* name) {
    if (!name || !name[0]) return 0;
    if (!strcmp(name, "Attic") || !strcmp(name, "SmallAttic") || !strcmp(name, "LargeAttic")) return 1;
    if (!strcmp(name, "Floor1_Large") || !strcmp(name, "Floor1_Small")) return 1;
    if (!strcmp(name, "Floor2_Large") || !strcmp(name, "Floor2_Small")) return 1;
    if (!strncmp(name, "Basement", 8) && name[8] >= '0' && name[8] <= '4' && !name[9]) return 1;
    return 0;
}

static inline void ah_room_label_zh(const char* room, char out[64]) {
    if (!strcmp(room, "Floor1_Large")) ah_str_copy(out, 64, "1楼左侧(大)");
    else if (!strcmp(room, "Floor1_Small")) ah_str_copy(out, 64, "1楼右侧(小)");
    else if (!strcmp(room, "Floor2_Small")) ah_str_copy(out, 64, "2楼左侧(小)");
    else if (!strcmp(room, "Floor2_Large")) ah_str_copy(out, 64, "2楼右侧(大)");
    else if (!strcmp(room, "Attic") || !strcmp(room, "SmallAttic") || !strcmp(room, "LargeAttic"))
        ah_str_copy(out, 64, "阁楼");
    else if (!strncmp(room, "Basement", 8) && room[8] >= '0' && room[8] <= '4' && !room[9])
        snprintf(out, 64, "地下 %d 层", (int)(room[8] - '0' + 1));
    else
        ah_str_copy(out, 64, room);
}

static inline int ah_enum_rooms(void* scene, ah_byte** out, unsigned* n) {
    ah_byte* list = (ah_byte*)ah_ptr(ah_ptr(scene, 0x20), 0x3ed0);
    int size = ah_int32(list, 12);
    ah_byte** data = (ah_byte**)ah_ptr(list, 16);
    if (size < 1 || size > AH_MAX_ROOMS || !data) return 0;
    *n = 0;
    for (int i = 0; i < size; i++) {
        ah_byte* room = (ah_byte*)ah_ptr(data, (size_t)i * 8);
        ah_byte dead = 1;
        if (!room || !ah_read_bytes(room + 15, &dead, 1)) return 0;
        if (!dead) out[(*n)++] = room;
    }
    return *n > 0;
}

static inline int ah_capture_items(AHItem* items, unsigned* n, void** inventory) {
    ah_byte* inv = (ah_byte*)ah_ptr(ah_base, AH_RVA_INVENTORY_PTR);
    unsigned size = 0;
    if (!ah_read_bytes(inv ? inv + 0x3c : NULL, &size, 4) || size > AH_MAX_ITEMS) return 0;
    if (size == 0) {
        *n = 0;
        if (inventory) *inventory = inv;
        return 1;
    }
    ah_byte** entries = (ah_byte**)ah_ptr(inv, 0x40);
    if (!entries) return 0;
    for (unsigned i = 0; i < size; i++) {
        AHItem* v = &items[i];
        memset(v, 0, sizeof(*v));
        v->entry = (ah_byte*)ah_ptr(entries, i * 8);
        if (!v->entry ||
            !ah_read_bytes(v->entry, &v->id, 8) ||
            !ah_read_bytes(v->entry + 0x28, &v->variant, 8) ||
            !ah_gstr(v->entry + 8, v->name) ||
            !ah_gstr(v->entry + 0x30, v->room) ||
            !ah_read_bytes(v->entry + 0x50, v->placement, 20)) {
            return 0;
        }
        for (unsigned j = 0; j < i; j++) {
            if (items[j].id == v->id) return 0;
        }
    }
    *n = size;
    if (inventory) *inventory = inv;
    return 1;
}

static inline int ah_items_equal(const AHItem* a, const AHItem* b) {
    return a->id == b->id && a->variant == b->variant &&
           !strcmp(a->name, b->name) && !strcmp(a->room, b->room) &&
           !memcmp(a->placement, b->placement, 20) && a->entry == b->entry;
}

static inline int ah_enum_pieces(void* scene, ah_byte** out, unsigned* n) {
    ah_byte* list = (ah_byte*)ah_ptr(ah_ptr(scene, 0x20), 0x3f00);
    unsigned size = 0;
    if (!ah_read_bytes(list ? list + 12 : NULL, &size, 4) || size > AH_MAX_ITEMS) return 0;
    ah_byte** data = (ah_byte**)ah_ptr(list, 16);
    *n = 0;
    for (unsigned i = 0; i < size; i++) {
        ah_byte* p = (ah_byte*)ah_ptr(data, i * 8);
        ah_byte state[2] = {0};
        if (!p || !ah_read_bytes(p + 0x2b0, state, 2)) return 0;
        if (state[0] || state[1]) return 0; /* Drag in progress */
        ah_byte dead = 1;
        if (!ah_read_bytes(p + 15, &dead, 1)) return 0;
        if (!dead) out[(*n)++] = p;
    }
    return 1;
}

static inline int ah_room_stats(ah_byte* room, double stats[AH_STATS]) {
    static const char* stat_names[AH_STATS] = {"Comfort", "Stimulation", "Health", "Evolution", "Appeal"};
    memset(stats, 0, AH_STATS * sizeof(double));
    AH_FN(void(*)(void*), AH_RVA_ROOM_STATS)(room);
    ah_byte* first = (ah_byte*)ah_ptr(room, 0x140);
    ah_byte* last = (ah_byte*)ah_ptr(room, 0x148);
    if (first == last) return 1;
    if (!first || last < first || (last - first) % 40 || (last - first) / 40 > 512) return 0;
    for (ah_byte* p = first; p < last; p += 40) {
        char name[128];
        double val = 0.0;
        if (!ah_gstr(p, name) || !ah_read_bytes(p + 32, &val, 8) || !isfinite(val)) return 0;
        for (int j = 0; j < AH_STATS; j++) {
            if (!strcmp(name, stat_names[j])) stats[j] += val;
        }
    }
    return 1;
}

static inline ah_byte* ah_prop_lookup(void* def, const char* name) {
    AHGameString key = {{0}, strlen(name), 15};
    if (key.size > 15) return NULL;
    memcpy(key.data, name, key.size + 1);
    return AH_FN(ah_byte*(*)(void*, void*), AH_RVA_DICT_LOOKUP)(def, &key);
}

static inline int ah_read_item_meta(const AHItem* item, AHShape* shape, int* utility) {
    static const char* stat_names[AH_STATS] = {"Comfort", "Stimulation", "Health", "Evolution", "Appeal"};
    ah_byte* mgr = (ah_byte*)ah_ptr(ah_base, AH_RVA_DATAMGR_PTR);
    if (!mgr) return 0;
    ah_byte* def = AH_FN(ah_byte*(*)(void*, void*), AH_RVA_DICT_LOOKUP)(mgr + 0xd48, item->entry + 8);
    if (!def || ah_int32(def, 0xa8) != 3) return 0;
    ah_byte* removed = ah_prop_lookup(def, "removed");
    ah_byte rm_flag = 0;
    if (ah_int32(removed, 0xa8) == 5 && ah_read_bytes(removed + 0x60, &rm_flag, 1) && rm_flag) return 0;
    ah_byte* start = (ah_byte*)ah_ptr(def, 0x38);
    ah_byte* end = (ah_byte*)ah_ptr(def, 0x40);
    if (start != end && (!start || end < start || (end - start) % 0xb0 || (end - start) / 0xb0 > 256)) return 0;
    *utility = 0;
    shape->is_chastity_idol = 0;
    shape->is_fight_idol = 0;
    int effects = 0;
    for (ah_byte* p = start; p < end; p += 0xb0) {
        char name[128];
        if (!ah_gstr(p + 0x88, name)) return 0;
        if (!strcmp(name, "name") || !strcmp(name, "desc") || !strcmp(name, "set") ||
            !strcmp(name, "special") || !strcmp(name, "can_be_rare") || !strcmp(name, "removed")) continue;
        if (ah_int32(p, 0xa8) != 2) return 0;
        double value = 0.0;
        if (!ah_read_bytes(p + 0x58, &value, 8) || !isfinite(value)) return 0;
        effects++;
        int j = 0;
        while (j < AH_STATS && strcmp(name, stat_names[j])) j++;
        if (j < AH_STATS) shape->stats[j] += value * ((item->variant & 2) ? 2.0 : 1.0);
        else if (!strcmp(name, "BreedSuppression") && value > 0.0) shape->is_chastity_idol = 1;
        else if (!strcmp(name, "FightRisk") && value > 0.0) shape->is_fight_idol = 1;
        else if (value != 0.0) *utility = 1;
    }
    if (!effects) shape->stats[0] = (item->variant & 2) ? 2.0 : 1.0;
    if (!strcmp(item->name, "special_suppressoridol")) shape->is_chastity_idol = 1;
    if (!strcmp(item->name, "special_fightidol")) shape->is_fight_idol = 1;
    return 1;
}

static inline int ah_read_item_shape(const AHItem* item, AHShape* shape, ah_byte* asset) {
    ah_byte* data = AH_FN(ah_byte*(*)(void*, void*), AH_RVA_SHAPE_LOOKUP)(asset + 0x38, item->entry + 8);
    ah_byte cells[576];
    if (!data || !ah_read_bytes(data + 4, cells, 576)) return 0;
    shape->count = 0;
    shape->solid = 0;
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 24; x++) {
            ah_byte v = cells[y * 24 + x];
            if (v) {
                if (v > 5) return 0;
                shape->cells[shape->count++] = (AHCell){(unsigned char)x, (unsigned char)y, v};
                if (v <= 2 || v == 5) shape->solid++;
            }
        }
    }
    return shape->count > 0;
}

typedef struct {
    void* component;
    int64_t cat_id;
    void* room_ptr;
    char room_name[64];
} AHLiveCat;

static inline int ah_enum_live_cats(void* scene, AHLiveCat* out, int max_cats) {
    uint32_t cap = 0, size = 0;
    void** data = NULL;
    void* list = ah_ptr(scene, 0x18);
    if (!list ||
        !ah_read_bytes(list, &cap, 4) ||
        !ah_read_bytes((ah_byte*)list + 4, &size, 4) ||
        !ah_read_bytes((ah_byte*)list + 8, &data, 8) ||
        size == 0 || size > cap || size > 65536 || !data) {
        return 0;
    }
    void* expected_vt = ah_base + AH_RVA_HOUSECAT_VT;
    int count = 0;
    for (uint32_t i = 0; i < size && count < max_cats; i++) {
        void* comp = ah_ptr(data, (size_t)i * 8);
        void* vt = NULL;
        ah_byte dead = 1;
        if (!comp || !ah_read_bytes(comp, &vt, 8) || vt != expected_vt) continue;
        if (!ah_read_bytes((ah_byte*)comp + 0x0f, &dead, 1) || dead) continue;
        int64_t cid = 0;
        void* rptr = NULL;
        if (!ah_read_bytes((ah_byte*)comp + 0x80, &cid, 8) || cid <= 0) continue;
        ah_read_bytes((ah_byte*)comp + 0xe8, &rptr, 8);
        out[count].component = comp;
        out[count].cat_id = cid;
        out[count].room_ptr = rptr;
        out[count].room_name[0] = 0;
        if (rptr) {
            char rbuf[128] = {0};
            if (ah_gstr((const ah_byte*)rptr + 0x40, rbuf)) {
                ah_str_copy(out[count].room_name, sizeof(out[count].room_name), rbuf);
            }
        }
        count++;
    }
    return count;
}

#endif
