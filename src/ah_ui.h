#ifndef AH_UI_H
#define AH_UI_H

#include "ah_types.h"
#include "ah_config.h"
#include "ah_sqlite_save.h"
#include "ah_furniture_solver.h"
#include "ah_cat_planner.h"
#include "ah_transaction.h"
#include "../build/ah_ui_layout.h"

typedef unsigned char (*AHInputFn)(void*, void*);
typedef unsigned char (*AHHitFn)(void*);

static AHInputFn ah_orig_input = NULL;
static AHHitFn ah_orig_hit = NULL;
static AHUpdateFn ah_orig_hover = NULL;

enum {
    AH_TAB_STRAT = 0,
    AH_TAB_PREV  = 1,
    AH_TAB_CULL  = 2,
    AH_TAB_PROT  = 3
};

enum {
    AH_SND_SELECT = 0,
    AH_SND_RESET  = 1,
    AH_SND_CLOSE  = 2,
    AH_SND_CHECK  = 3,
    AH_SND_UNCHECK = 4
};

typedef struct {
    ah_byte* renderer;
    uint64_t generation;
    char text[40][AH_TEXT_BYTES];
    uint64_t text_written;
    ah_byte* feedback[3][24];
    int feedback_count;
    int visible;
    int content_ready;
} AHControl;

static struct {
    void* owner;
    void* scene;
    uint64_t owner_gen;
    int modal;      /* 0=closed, 1=open */
    int tab;        /* 0..3 */
    int captured;
    int page_cull;
    int page_prot;
    int dirty;
    char status[256];
    AHControl launcher;
    AHControl shade;
    AHControl panel;
    AHControl tab_strat;
    AHControl tab_prev;
    AHControl tab_cull;
    AHControl tab_cats;
    AHControl prev_rows[5];
    AHControl cat_rows[AH_ROWS_PER_PAGE];
    int64_t cull_sel[AH_MAX_CATS];
    int cull_sel_count;
    int confirm_multi_cull;
    int64_t confirm_single_id;
} ah_ui = {0};

static AHConfig ah_cfg;
static AHHousePlan ah_plan;
static AHPedigreeData ah_pedigree;
static int ah_plan_ready = 0;
static int ah_snap_loaded = 0;
static int ah_snap_cats = 0;
static int ah_snap_rooms = 0;

/* Worker input snapshot */
static struct {
    AHConfig cfg;
    int room_count;
    AHRoomInput rooms[AH_MAX_ROOMS];
    AHFurniturePool pool;
    AHLiveCat live_cats[AH_MAX_CATS];
    int live_cat_count;
    AHHousePlan out_plan;
    AHPedigreeData out_ped;
    int ok;
} ah_work;

static HANDLE ah_worker = NULL;
static volatile LONG ah_cancel = 0;
static int ah_ui_enabled = 0;

static inline int ah_ctrl_valid(AHControl* c) {
    ah_byte dead = 1;
    return c->renderer && ah_gen(c->renderer) == c->generation &&
           ah_read_bytes(c->renderer + 15, &dead, 1) && !dead;
}

static inline void ah_ctrl_hide(AHControl* c) {
    if (!c->visible) return;
    c->visible = 0;
    c->content_ready = 0;
    if (ah_ctrl_valid(c)) c->renderer[0x51] = 0;
}

static inline void* ah_layer_camera(int layer) {
    ah_byte* list = (ah_byte*)ah_ptr(ah_ptr(ah_ui.scene, 0x20), 0x70);
    int n = ah_int32(list, 12);
    ah_byte* data = (ah_byte*)ah_ptr(list, 16);
    if (n < 0 || n > 64 || !data) return NULL;
    for (int i = 0; i < n; i++) {
        ah_byte* cam = (ah_byte*)ah_ptr(data, (size_t)i * 8);
        ah_byte* mask = (ah_byte*)ah_ptr(cam, 0xc8);
        if (mask && ((unsigned)ah_int32(mask, (size_t)(layer / 32) * 4) & (1u << (layer % 32)))) {
            return cam;
        }
    }
    return NULL;
}

static inline void ah_ctrl_show(AHControl* c, const char* symbol, double x, double y, double scale, int layer) {
    if (!ah_ctrl_valid(c)) {
        memset(c, 0, sizeof(*c));
        void* entity = AH_FN(void*(*)(void*), AH_RVA_CREATE_ENTITY)(ah_ui.scene);
        if (!entity) return;
        c->renderer = AH_FN(ah_byte*(*)(void*, void*, const char*), AH_RVA_SPAWN_SWF)(ah_ui.scene, entity, symbol);
        if (!c->renderer) return;
        c->generation = ah_gen(c->renderer);
        memcpy(c->renderer + 0x54, &layer, 4);
        if (c->renderer[0x11]) {
            AHUpdateFn notify = (AHUpdateFn)ah_ptr(ah_ptr(c->renderer, 0), 0x30);
            if (notify) notify(c->renderer);
        }
    }
    ah_byte* t = (ah_byte*)ah_ptr(c->renderer, 0x40);
    if (!t) return;
    memcpy(t + 0x80, &x, 8);
    memcpy(t + 0x88, &y, 8);
    scale *= 32.0;
    memcpy(t + 0x98, &scale, 8);
    memcpy(t + 0xa0, &scale, 8);
    c->renderer[0x51] = 1;
    c->visible = 1;
    if (!c->feedback_count &&
        (!strcmp(symbol, "AHLauncher") || !strcmp(symbol, "AHPanel") ||
         !strcmp(symbol, "AHTabStrat") || !strcmp(symbol, "AHTabPrev") ||
         !strcmp(symbol, "AHTabCull")  || !strcmp(symbol, "AHTabCats") ||
         !strcmp(symbol, "AHCatRow"))) {
        void* clip = ah_ptr(c->renderer, 0x80);
        for (int i = 0; clip && i < 24; i++) {
            for (int st = 0; st < 3; st++) {
                char name[16];
                snprintf(name, sizeof(name), "fx%d_%d", st, i);
                AHGameString key = {{0}, strlen(name), 15};
                memcpy(key.data, name, key.size + 1);
                c->feedback[st][i] = (ah_byte*)AH_FN(void*(*)(void*, void*), AH_RVA_FIND_CHILD)(clip, &key);
            }
            if (!c->feedback[0][i] || !c->feedback[1][i] || !c->feedback[2][i]) break;
            c->feedback_count++;
        }
    }
    for (int i = 0; i < c->feedback_count; i++) {
        for (int st = 0; st < 3; st++) {
            c->feedback[st][i][8] &= (ah_byte)~0x20;
        }
    }
}

static inline void ah_ctrl_fb(AHControl* c, int idx, int state) {
    if (ah_ctrl_valid(c) && idx >= 0 && idx < c->feedback_count) {
        c->feedback[state][idx][8] |= 0x20;
    }
}

static inline int ah_ctrl_point(AHControl* c, double p[2]) {
    if (!ah_ctrl_valid(c) || !c->renderer[0x51]) return 0;
    void* cam = ah_layer_camera(ah_int32(c->renderer, 0x54));
    void* clip = ah_ptr(c->renderer, 0x80);
    if (!cam || !clip) return 0;
    double world[2] = {0};
    AH_FN(double*(*)(void*, double*), AH_RVA_CAM_MOUSE)(cam, world);
    AH_FN(void(*)(void*, double*, double*, void*, double), AH_RVA_WORLD_TO_LOCAL)(c->renderer, p, world, clip, 1.0);
    return isfinite(p[0]) && isfinite(p[1]);
}

static inline int ah_inside(const double p[2], double x, double y, double w, double h) {
    return p[0] >= x && p[0] < x + w && p[1] >= y && p[1] < y + h;
}

static inline int ah_hit_box(const AHUIBox* boxes, unsigned cnt, const double p[2]) {
    for (unsigned i = 0; i < cnt; i++) {
        if (ah_inside(p, boxes[i].x, boxes[i].y, boxes[i].w, boxes[i].h)) return (int)i;
    }
    return -1;
}

static inline int ah_set_text_raw(AHControl* c, const char* name, const char* utf8) {
    if (!ah_ctrl_valid(c)) return 0;
    size_t klen = strlen(name);
    if (klen > 15) return 0;
    AHGameString key = {{0}, klen, 15};
    memcpy(key.data, name, klen + 1);
    void* clip = ah_ptr(c->renderer, 0x80);
    if (!clip) return 0;
    void* child = AH_FN(void*(*)(void*, void*), AH_RVA_FIND_CHILD)(clip, &key);
    if (!child) return 0;
    wchar_t wide[AH_TEXT_BYTES];
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8 ? utf8 : "", -1, wide, AH_TEXT_BYTES);
    if (n <= 0) return 0;
    AHGameString wtext = {{0}, 0, 7};
    AH_FN(void*(*)(void*, const wchar_t*, size_t), AH_RVA_WSTR_ASSIGN)(&wtext, wide, (size_t)n - 1);
    /* Native SetText (0x98e8a0) takes std::wstring by value and tail-calls 0x52290 to destroy wtext. */
    AH_FN(void(*)(void*, void*, ah_byte, ah_byte), AH_RVA_SET_TEXT)(child, &wtext, 0, 0);
    return 1;
}

static inline int ah_ctrl_text(AHControl* c, int slot, const char* name, const char* utf8) {
    if (!ah_ctrl_valid(c) || slot < 0 || slot >= 40) return 0;
    uint64_t bit = 1ULL << slot;
    if ((c->text_written & bit) && !strcmp(c->text[slot], utf8 ? utf8 : "")) return 1;
    if (!ah_set_text_raw(c, name, utf8)) return 0;
    ah_str_copy(c->text[slot], AH_TEXT_BYTES, utf8 ? utf8 : "");
    c->text_written |= bit;
    return 1;
}

static inline int ah_ui_live(void) {
    if (!ah_ui_enabled || ah_initialized != 2 || !ah_ui.owner ||
        ah_gen(ah_ui.owner) != ah_ui.owner_gen) return 0;
    ah_byte covered = 1, paused = 1;
    return ah_read_bytes((ah_byte*)ah_ui.scene + 0x4da, &covered, 1) && !covered &&
           ah_read_bytes((ah_byte*)ah_ui.scene + 0x4b0, &paused, 1) && !paused;
}

static inline void ah_ui_sound(int action) {
    static const char* events[] = {
        "SelectorWidget_Button_Left_Click",
        "Button_Settings_Back_Click",
        "CloseButton_Click",
        "ToggleButton_On_Press",
        "ToggleButton_Off_Press"
    };
    if (!ah_ui_live() || !ah_ptr(ah_ui.owner, 0x18)) return;
    void* audio = AH_FN(void*(*)(void*), AH_RVA_GET_AUDIO)(ah_ui.owner);
    if (!audio) return;
    AHGameString ev = {{0}, 0, 15};
    AH_FN(void*(*)(void*, const char*, size_t), AH_RVA_NSTR_ASSIGN)(&ev, events[action], strlen(events[action]));
    AH_FN(void(*)(void*, void*, double, double, double, ah_byte), AH_RVA_AUDIO_PLAY)(audio, &ev, 1.0, 1.0, 0.0, 0);
}

static inline int ah_ui_pressed(void) {
    return ah_ui.captured && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
}

static inline void ah_set_status(const char* msg) {
    ah_str_copy(ah_ui.status, sizeof(ah_ui.status), msg);
    ah_log_msg(msg);
    ah_ui.dirty = 1;
}

static inline void ah_load_initial_snapshot(void) {
    if (ah_snap_loaded || !ah_ui.scene) return;
    ah_snap_loaded = 1;
    AHLiveCat live[AH_MAX_CATS];
    int lcnt = ah_enum_live_cats(ah_ui.scene, live, AH_MAX_CATS);
    ah_byte* rptrs[AH_MAX_ROOMS];
    unsigned nr = 0;
    if (ah_enum_rooms(ah_ui.scene, rptrs, &nr)) {
        int normal_r = 0;
        for (unsigned r = 0; r < nr; r++) {
            char rn[128] = {0};
            if (ah_gstr(rptrs[r] + 0x40, rn) && ah_is_normal_room_name(rn)) normal_r++;
        }
        ah_snap_rooms = normal_r;
    }
    int64_t ids[AH_MAX_CATS];
    for (int i = 0; i < lcnt; i++) ids[i] = live[i].cat_id;
    AHCatInfo* cats = (AHCatInfo*)malloc(sizeof(AHCatInfo) * AH_MAX_CATS);
    if (!cats) return;
    int ccnt = 0, day = 1;
    wchar_t spath[MAX_PATH] = {0};
    if (ah_find_and_load_active_save(ids, lcnt, cats, &ccnt, &ah_pedigree, &day, spath)) {
        for (int i = 0; i < ccnt; i++) {
            if (lcnt > 0) cats[i].in_house = 0;
            for (int l = 0; l < lcnt; l++) {
                if (live[l].cat_id == cats[i].cat_id) {
                    cats[i].in_house = 1;
                    cats[i].live_component = live[l].component;
                    ah_str_copy(cats[i].current_room, sizeof(cats[i].current_room), live[l].room_name);
                    break;
                }
            }
        }
        int clean7 = ah_count_clean_all7(cats, ccnt);
        for (int i = 0; i < ccnt; i++) {
            ah_eval_cat_protection_ctx(&cats[i], &ah_cfg, clean7);
        }
        memcpy(ah_plan.cats, cats, (size_t)ccnt * sizeof(AHCatInfo));
        ah_plan.cat_count = ccnt;
        int house_alive = 0;
        for (int i = 0; i < ccnt; i++) if (ah_cat_is_alive_in_house(&cats[i])) house_alive++;
        ah_snap_cats = house_alive;
    }
    free(cats);
}

static DWORD WINAPI ah_worker_proc(LPVOID ignored) {
    (void)ignored;
    AHHousePlan* p = &ah_work.out_plan;
    memset(p, 0, sizeof(*p));
    p->strategy = ah_work.cfg.strategy;
    p->room_count = ah_work.room_count;

    if (ah_work.cfg.rearrange_furniture) {
        double out_stats[AH_MAX_ROOMS][AH_STATS];
        if (!ah_solve_house_furniture(
                ah_work.cfg.strategy, ah_work.cfg.include_utilities,
                ah_work.rooms, ah_work.room_count, &ah_work.pool,
                p->after_items, out_stats, &ah_cancel)) {
            ah_str_copy(p->error_msg, sizeof(p->error_msg), "家具布局求解失败，请重试");
            ah_work.ok = 0;
            return 0;
        }
        for (int r = 0; r < p->room_count; r++) {
            memcpy(p->rooms[r].after_stats, out_stats[r], sizeof(out_stats[r]));
        }
    } else {
        int roles[AH_MAX_ROOMS];
        /* Assign roles by area descending even if furniture isn't moved */
        int order[AH_MAX_ROOMS];
        for (int r = 0; r < p->room_count; r++) order[r] = r;
        for (int i = 0; i < p->room_count - 1; i++) {
            for (int j = i + 1; j < p->room_count; j++) {
                if (ah_work.rooms[order[j]].area > ah_work.rooms[order[i]].area) {
                    int t = order[i]; order[i] = order[j]; order[j] = t;
                }
            }
        }
        ah_assign_room_roles(ah_work.cfg.strategy, p->room_count, roles);
        for (int i = 0; i < p->room_count; i++) {
            ah_work.rooms[order[i]].role = roles[i];
        }
        for (int i = 0; i < ah_work.pool.count; i++) {
            p->after_items[i] = ah_work.pool.items[i];
        }
        for (int r = 0; r < p->room_count; r++) {
            memcpy(p->rooms[r].after_stats, ah_work.rooms[r].current_stats, sizeof(double) * AH_STATS);
        }
    }

    p->item_count = ah_work.pool.count;
    for (int i = 0; i < p->item_count; i++) {
        p->before_items[i] = ah_work.pool.items[i];
        p->item_is_chastity[i] = (unsigned char)(ah_work.pool.shapes[i].is_chastity_idol ? 1 : 0);
        if (!ah_same_item_placement(&p->before_items[i], &p->after_items[i])) {
            p->furniture_moves++;
        }
    }
    for (int r = 0; r < p->room_count; r++) {
        ah_str_copy(p->rooms[r].name, sizeof(p->rooms[r].name), ah_work.rooms[r].name);
        p->rooms[r].width = ah_work.rooms[r].width;
        p->rooms[r].height = ah_work.rooms[r].height;
        p->rooms[r].area = ah_work.rooms[r].area;
        p->rooms[r].role = ah_work.rooms[r].role;
        memcpy(p->rooms[r].before_stats, ah_work.rooms[r].current_stats, sizeof(double) * AH_STATS);
        p->rooms[r].live_room = ah_work.rooms[r].live_room;
    }

    int64_t ids[AH_MAX_CATS];
    for (int i = 0; i < ah_work.live_cat_count; i++) ids[i] = ah_work.live_cats[i].cat_id;
    int day = 1;
    wchar_t spath[MAX_PATH] = {0};
    if (!ah_find_and_load_active_save(
            ids, ah_work.live_cat_count, p->cats, &p->cat_count, &ah_work.out_ped, &day, spath)) {
        ah_str_copy(p->error_msg, sizeof(p->error_msg), "未找到匹配的本地存档(.sav)，无法读取猫咪属性");
        ah_work.ok = 0;
        return 0;
    }

    for (int i = 0; i < p->cat_count; i++) {
        if (ah_work.live_cat_count > 0) p->cats[i].in_house = 0;
        for (int l = 0; l < ah_work.live_cat_count; l++) {
            if (ah_work.live_cats[l].cat_id == p->cats[i].cat_id) {
                p->cats[i].in_house = 1;
                p->cats[i].live_component = ah_work.live_cats[l].component;
                ah_str_copy(p->cats[i].current_room, sizeof(p->cats[i].current_room), ah_work.live_cats[l].room_name);
                break;
            }
        }
    }

    ah_plan_cats_and_culls(&ah_work.cfg, &ah_work.out_ped, p);
    p->valid = 1;
    ah_work.ok = 1;
    return 0;
}

static inline void ah_start_calculate(void) {
    if (ah_worker || ah_tx.cat_queue.active) return;
    void* scene = ah_ui.scene;
    if (!scene) return;

    memset(&ah_work, 0, sizeof(ah_work));
    ah_work.cfg = ah_cfg;

    ah_byte* rptrs[AH_MAX_ROOMS];
    unsigned nr = 0;
    if (!ah_enum_rooms(scene, rptrs, &nr)) {
        ah_set_status("无法读取家园房间列表。");
        return;
    }
    for (unsigned i = 0; i < nr && ah_work.room_count < AH_MAX_ROOMS; i++) {
        char rn[128] = {0};
        if (!ah_gstr(rptrs[i] + 0x40, rn) || !ah_is_normal_room_name(rn)) continue;
        int dims[2] = {0};
        if (!ah_read_bytes(rptrs[i] + 0xf0, dims, 8) || dims[0] < 1 || dims[1] < 1 ||
            dims[0] > 64 || dims[1] > 64) continue;
        AHRoomInput* ri = &ah_work.rooms[ah_work.room_count++];
        ah_str_copy(ri->name, sizeof(ri->name), rn);
        ri->width = dims[0];
        ri->height = dims[1];
        ri->live_room = rptrs[i];
        if (!ah_read_bytes(ah_ptr(rptrs[i], 0x108), ri->base_grid, (size_t)dims[0] * dims[1])) {
            ah_set_status("无法读取房间模板网格。");
            return;
        }
        int area = 0;
        for (int c = 0; c < dims[0] * dims[1]; c++) if (ri->base_grid[c] < 6) area++;
        ri->area = area;
        if (!ah_room_stats(rptrs[i], ri->current_stats)) {
            ah_set_status("无法读取房间实时属性。");
            return;
        }
        memcpy(ri->base_stats, ri->current_stats, sizeof(ri->base_stats));
    }
    if (ah_work.room_count == 0) {
        ah_set_status("未检测到可用普通房间。");
        return;
    }

    unsigned icnt = 0;
    void* inv = NULL;
    if (!ah_capture_items(ah_work.pool.items, &icnt, &inv)) {
        ah_set_status("无法读取家具库存。");
        return;
    }
    ah_work.pool.count = (int)icnt;

    AHGameString path = {{0}, 0, 15};
    const char* fn = "data/furniture_info.data";
    AH_FN(void*(*)(void*, const char*, size_t), AH_RVA_NSTR_ASSIGN)(&path, fn, strlen(fn));
    ah_byte* asset = AH_FN(ah_byte*(*)(void*, void*), AH_RVA_LOAD_ASSET)(NULL, &path);
    if (!asset) {
        ah_set_status("无法加载家具形状数据。");
        return;
    }

    for (int i = 0; i < ah_work.pool.count; i++) {
        AHItem* it = &ah_work.pool.items[i];
        int util = 0;
        int ok = ah_read_item_meta(it, &ah_work.pool.shapes[i], &util) &&
                 ah_read_item_shape(it, &ah_work.pool.shapes[i], asset);
        ah_work.pool.shapes[i].utility = util;

        int ridx = -1;
        if (it->room[0]) {
            for (int r = 0; r < ah_work.room_count; r++) {
                if (!strcmp(it->room, ah_work.rooms[r].name)) { ridx = r; break; }
            }
        }
        ah_work.pool.orig_room_idx[i] = ridx;

        int is_poop = (strcmp(it->name, "poop") == 0);
        int is_feeder = (strcmp(it->name, "autofeeder") == 0);
        int immovable = !ok || is_feeder || (is_poop && !ah_cfg.clean_poop_on_apply) ||
                        (it->room[0] && ridx < 0);
        if (is_poop && ah_cfg.clean_poop_on_apply) {
            /* Treat poop as removed for preview stats & grid */
            immovable = 1;
            if (ridx >= 0) {
                for (int j = 0; j < AH_STATS; j++) {
                    ah_work.rooms[ridx].base_stats[j] -= ah_work.pool.shapes[i].stats[j];
                }
            }
        } else if (immovable) {
            if (ridx >= 0) {
                AHRoomProblem tmp_p;
                memset(&tmp_p, 0, sizeof(tmp_p));
                tmp_p.width = ah_work.rooms[ridx].width;
                tmp_p.height = ah_work.rooms[ridx].height;
                AHPlacement v = {it->placement[0], it->placement[1], it->placement[2], it->placement[3], 1};
                ah_stamp(&tmp_p, ah_work.rooms[ridx].base_grid, &ah_work.pool.shapes[i], v);
            }
        } else {
            /* Movable item: subtract from its current room's base_stats */
            if (ridx >= 0) {
                for (int j = 0; j < AH_STATS; j++) {
                    ah_work.rooms[ridx].base_stats[j] -= ah_work.pool.shapes[i].stats[j];
                }
            }
        }
        ah_work.pool.immovable[i] = (unsigned char)immovable;
    }

    ah_work.live_cat_count = ah_enum_live_cats(scene, ah_work.live_cats, AH_MAX_CATS);
    if (ah_work.live_cat_count <= 0) {
        ah_set_status("未检测到家园中的猫咪。");
        return;
    }

    InterlockedExchange(&ah_cancel, 0);
    ah_worker = CreateThread(NULL, 0, ah_worker_proc, NULL, 0, NULL);
    ah_set_status(ah_worker ? "正在计算全屋家具与猫咪最优方案……" : "无法启动计算线程。");
}

static inline void ah_poll_worker(void) {
    if (!ah_worker || WaitForSingleObject(ah_worker, 0) != WAIT_OBJECT_0) return;
    CloseHandle(ah_worker);
    ah_worker = NULL;
    if (InterlockedCompareExchange(&ah_cancel, 0, 0)) {
        ah_set_status("已取消计算。");
        return;
    }
    if (!ah_work.ok || !ah_work.out_plan.valid) {
        ah_set_status(ah_work.out_plan.error_msg[0] ? ah_work.out_plan.error_msg : "方案计算失败。");
        return;
    }
    ah_plan = ah_work.out_plan;
    ah_pedigree = ah_work.out_ped;
    ah_plan_ready = 1;
    ah_ui.cull_sel_count = 0;
    ah_ui.confirm_multi_cull = 0;
    ah_ui.confirm_single_id = 0;
    int alive_in_house = 0;
    for (int i = 0; i < ah_plan.cat_count; i++) {
        if (ah_cat_is_alive_in_house(&ah_plan.cats[i])) alive_in_house++;
    }
    ah_snap_cats = alive_in_house;
    ah_snap_rooms = ah_plan.room_count;
    int stayed = alive_in_house - ah_plan.cat_moves;
    if (stayed < 0) stayed = 0;
    if (ah_log) {
        ah_log("AutoHouse", "Plan ready: live=%d alive_in_house=%d moved=%d stayed=%d furn_moves=%d culls=%d",
            ah_work.live_cat_count, alive_in_house, ah_plan.cat_moves, stayed, ah_plan.furniture_moves, ah_plan.cull_count);
        for (int r = 0; r < ah_plan.room_count; r++) {
            ah_log("AutoHouse", "  Room[%d] %s role=%d cats=%d",
                r, ah_plan.rooms[r].name, ah_plan.rooms[r].role, ah_plan.rooms[r].cat_count);
        }
    }
    ah_ui.page_cull = 0;
    ah_ui.tab = AH_TAB_PREV;
    char msg[256];
    snprintf(msg, sizeof(msg),
        "方案就绪：家园 %d 只猫（需换房 %d 只，原地 %d 只），搬家具 %d 件，建议淘汰 %d 只。请查看「方案预览」后点击应用。",
        alive_in_house, ah_plan.cat_moves, stayed, ah_plan.furniture_moves, ah_plan.cull_count);
    ah_set_status(msg);
}

static inline void ah_execute_apply(void* ui) {
    if (ah_worker || ah_tx.cat_queue.active) return;
    if (!ah_plan_ready || !ah_plan.valid) {
        ah_set_status("请先点击「计算方案」。");
        return;
    }
    void* scene = ah_ui.scene;
    int cleaned_poop = 0;
    if (ah_cfg.clean_poop_on_apply) {
        if (!ah_clean_all_poop(scene, &cleaned_poop)) {
            ah_set_status("清理大便失败，已中止应用。");
            return;
        }
    }

    int furn_ok = 1;
    if (ah_cfg.rearrange_furniture) {
        if (!ah_tx_begin(ui)) {
            ah_set_status("房间正忙或有家具正在拖拽，无法应用。");
            return;
        }
        /* Match current items by ID against plan->after_items */
        for (unsigned i = 0; i < ah_tx.item_count; i++) {
            int found = -1;
            for (int j = 0; j < ah_plan.item_count; j++) {
                if (ah_plan.after_items[j].id == ah_tx.before_items[i].id) {
                    found = j;
                    break;
                }
            }
            if (found < 0 || strcmp(ah_plan.after_items[found].name, ah_tx.before_items[i].name) != 0) {
                ah_set_status("家具库存已变化，请重新计算方案。");
                return;
            }
            ah_str_copy(ah_tx.after_items[i].room, sizeof(ah_tx.after_items[i].room), ah_plan.after_items[found].room);
            memcpy(ah_tx.after_items[i].placement, ah_plan.after_items[found].placement, 20);
        }
        /* Normalize draw orders 0..placed-1 */
        int order = 0;
        for (unsigned i = 0; i < ah_tx.item_count; i++) {
            if (ah_tx.after_items[i].room[0]) ah_tx.after_items[i].placement[4] = order++;
        }
        furn_ok = ah_tx_apply_furniture();
        if (!furn_ok) {
            ah_set_status("家具重排失败并已自动回滚，请重新计算方案。");
            return;
        }
    }

    if (ah_cfg.rearrange_cats) {
        if (!ah_queue_cat_moves(scene, &ah_plan, 1)) {
            ah_set_status("无法读取实时猫咪，猫咪未移动。");
            return;
        }
        if (ah_tx.cat_queue.total > 0) {
            ah_set_status("家具已布置，正在分批将猫咪安放到目标房间……");
            return;
        }
    }

    if (ah_plan.cull_count > 0) ah_ui.tab = AH_TAB_CULL;
    char msg[256];
    snprintf(msg, sizeof(msg),
        "全屋应用完成！清大便 %d 处，家具重排%s，建议淘汰 %d 只猫。",
        cleaned_poop, ah_cfg.rearrange_furniture ? "成功" : "跳过", ah_plan.cull_count);
    ah_set_status(msg);
}

static inline void ah_execute_undo(void* ui) {
    if (ah_worker || ah_tx.cat_queue.active) return;
    if (!ah_tx.undo_furn_ready && !ah_tx.undo_cat_ready) {
        ah_set_status("没有可撤销的全屋重排记录。");
        return;
    }
    int did_furn = 0, did_cat = 0;
    if (ah_tx.undo_furn_ready) {
        uint64_t gen = 0;
        if (ah_tx.refresh_pending || ui != ah_tx.saved_ui ||
            ah_ptr(ah_ptr(ui, 0x18), 8) != ah_tx.saved_scene ||
            !ah_read_bytes((ah_byte*)ui - 8, &gen, 8) || gen != ah_tx.saved_ui_gen ||
            !ah_tx_items_unchanged(ah_tx.after_items) || !ah_tx_check_grids(1, 0)) {
            ah_set_status("无法撤销家具：家具或场景状态已改变。");
            return;
        }
        if (!ah_tx_restore(ah_tx.before_items) || !ah_tx_check_grids(0, 0)) {
            ah_tx.undo_furn_ready = 0;
            ah_set_status("撤销家具失败，请检查存档。");
            return;
        }
        ah_tx.undo_furn_ready = 0;
        ah_tx.refresh_pending = 3;
        ah_tx.verify_pending = 2;
        did_furn = 1;
    }
    if (ah_tx.undo_cat_ready) {
        did_cat = ah_queue_undo_cat_moves(ah_ui.scene);
    }
    if (did_cat && ah_tx.cat_queue.total > 0) {
        ah_set_status("正在撤销猫咪与家具位置……");
    } else if (did_furn || did_cat) {
        ah_set_status("已撤销上一次全屋家具与猫咪重排。");
    }
}

static inline int ah_cull_is_selected(int64_t cid) {
    for (int i = 0; i < ah_ui.cull_sel_count; i++) {
        if (ah_ui.cull_sel[i] == cid) return 1;
    }
    return 0;
}

static inline void ah_cull_reset_confirm(void) {
    ah_ui.confirm_multi_cull = 0;
    ah_ui.confirm_single_id = 0;
}

static inline void ah_cull_toggle_sel(int64_t cid) {
    ah_cull_reset_confirm();
    for (int i = 0; i < ah_ui.cull_sel_count; i++) {
        if (ah_ui.cull_sel[i] == cid) {
            ah_ui.cull_sel[i] = ah_ui.cull_sel[--ah_ui.cull_sel_count];
            return;
        }
    }
    if (ah_ui.cull_sel_count < AH_MAX_CATS) {
        ah_ui.cull_sel[ah_ui.cull_sel_count++] = cid;
    }
}

static inline void ah_discard_selected_cats(const int64_t* ids, int count) {
    if (!ids || count <= 0 || !ah_ui.scene) return;
    int64_t todo[AH_MAX_CATS];
    int n = count < AH_MAX_CATS ? count : AH_MAX_CATS;
    memcpy(todo, ids, (size_t)n * sizeof(int64_t));

    int ok_cnt = 0, fail_cnt = 0;
    for (int k = 0; k < n; k++) {
        int64_t cid = todo[k];
        if (cid <= 0 || ah_is_protected_id(&ah_cfg, cid)) { fail_cnt++; continue; }
        if (ah_discard_live_cat(ah_ui.scene, cid)) {
            ok_cnt++;
            for (int i = 0; i < ah_plan.cat_count; i++) {
                if (ah_plan.cats[i].cat_id == cid) {
                    ah_plan.cats[i].in_house = 0;
                    ah_plan.cats[i].flags |= AH_FLAG_DONATED_MASK;
                    ah_plan.cats[i].live_component = NULL;
                    break;
                }
            }
        } else {
            fail_cnt++;
        }
    }

    if (ok_cnt > 0) {
        ah_tx.undo_cat_ready = 0;
        ah_tx.undo_cat_count = 0;
    }
    ah_ui.cull_sel_count = 0;
    ah_cull_reset_confirm();

    int alive = 0;
    for (int i = 0; i < ah_plan.cat_count; i++) {
        if (ah_cat_is_alive_in_house(&ah_plan.cats[i])) alive++;
    }
    ah_snap_cats = alive;
    if (ah_plan_ready) {
        ah_plan_cats_and_culls(&ah_cfg, &ah_pedigree, &ah_plan);
    }

    char msg[256];
    snprintf(msg, sizeof(msg), "已舍弃 %d 只猫（失败 %d），当前家园剩余 %d 只猫。", ok_cnt, fail_cnt, alive);
    ah_set_status(msg);
}

static inline void ah_ui_close(void) {
    InterlockedExchange(&ah_cancel, 1);
    ah_ui.modal = 0;
    ah_cull_reset_confirm();
    ah_ctrl_hide(&ah_ui.shade);
    ah_ctrl_hide(&ah_ui.panel);
    ah_ctrl_hide(&ah_ui.tab_strat);
    ah_ctrl_hide(&ah_ui.tab_prev);
    ah_ctrl_hide(&ah_ui.tab_cull);
    ah_ctrl_hide(&ah_ui.tab_cats);
    for (int i = 0; i < 5; i++) ah_ctrl_hide(&ah_ui.prev_rows[i]);
    for (int i = 0; i < AH_ROWS_PER_PAGE; i++) ah_ctrl_hide(&ah_ui.cat_rows[i]);
}

static inline void ah_refresh_panel_content(double x, double y, double s) {
    static const char* strat_names[AH_STRAT_COUNT] = {
        "开荒冲全7",
        "全7单边洗血闭环",
        "10变异全7轻度工厂",
        "极限技能/被动遗传",
        "战斗出征平衡流"
    };
    static const char* strat_descs[AH_STRAT_COUNT] = {
        "拉高吸引度引良种猫 + 贪心互补合全7 + 刺激>=32",
        "主产房与洗血房分离，严格控近亲 COI<0.20 稀释血脉",
        "主产+洗血+变异房(配禁欲雕像)+单性别储备协同",
        "主产房强冲刺激>=95 锁被动遗传，其余房间稳舒适",
        "高健康/舒适优先保障战斗驻留与幼猫房，兼顾育种"
    };
    static const char* opt_names[5] = {
        "重排全屋家具",
        "自动分配猫咪房间",
        "应用前一键清大便",
        "适配无负面变异Mod",
        "包含功能性家具(粮仓等)"
    };

    ah_ctrl_show(&ah_ui.panel, "AHPanel", x, y, s, 42);
    ah_ctrl_text(&ah_ui.panel, 0, "title", "AutoHouse 全屋家具与猫咪统筹");

    char tab2[64];
    if (ah_plan_ready) snprintf(tab2, sizeof(tab2), "建议淘汰(%d)", ah_plan.cull_count);
    else snprintf(tab2, sizeof(tab2), "建议淘汰");
    ah_ctrl_text(&ah_ui.panel, 1, "tab0", "策略配置");
    ah_ctrl_text(&ah_ui.panel, 2, "tab1", "方案预览");
    ah_ctrl_text(&ah_ui.panel, 3, "tab2", tab2);
    ah_ctrl_text(&ah_ui.panel, 4, "tab3", "猫咪保护");
    ah_ctrl_text(&ah_ui.panel, 5, "status", ah_ui.status[0] ? ah_ui.status : "就绪：选择育种策略后点击「计算方案」。");
    ah_ctrl_fb(&ah_ui.panel, 1 + ah_ui.tab, 1);

    if (ah_ui.tab == AH_TAB_STRAT) {
        ah_ctrl_hide(&ah_ui.tab_prev);
        ah_ctrl_hide(&ah_ui.tab_cull);
        ah_ctrl_hide(&ah_ui.tab_cats);
        for (int i = 0; i < 5; i++) ah_ctrl_hide(&ah_ui.prev_rows[i]);
        for (int i = 0; i < AH_ROWS_PER_PAGE; i++) ah_ctrl_hide(&ah_ui.cat_rows[i]);

        ah_ctrl_show(&ah_ui.tab_strat, "AHTabStrat", x, y - 98.0 * s, s, 42);
        for (int i = 0; i < 5; i++) {
            char rk[16], nk[16], dk[16];
            snprintf(rk, sizeof(rk), "srad%d", i);
            snprintf(nk, sizeof(nk), "snam%d", i);
            snprintf(dk, sizeof(dk), "sdsc%d", i);
            ah_ctrl_text(&ah_ui.tab_strat, i, rk, ah_cfg.strategy == i ? "●" : "");
            ah_ctrl_text(&ah_ui.tab_strat, 5 + i, nk, strat_names[i]);
            ah_ctrl_text(&ah_ui.tab_strat, 10 + i, dk, strat_descs[i]);
            if (ah_cfg.strategy == i) ah_ctrl_fb(&ah_ui.tab_strat, i, 1);
        }
        int opts[5] = {
            ah_cfg.rearrange_furniture, ah_cfg.rearrange_cats,
            ah_cfg.clean_poop_on_apply, ah_cfg.no_neg_mut_mode, ah_cfg.include_utilities
        };
        for (int i = 0; i < 5; i++) {
            char ck[16], lk[16];
            snprintf(ck, sizeof(ck), "ochk%d", i);
            snprintf(lk, sizeof(lk), "olbl%d", i);
            ah_ctrl_text(&ah_ui.tab_strat, 15 + i, ck, opts[i] ? "X" : "");
            ah_ctrl_text(&ah_ui.tab_strat, 20 + i, lk, opt_names[i]);
        }
        char hint[160];
        snprintf(hint, sizeof(hint),
            "当前家园: %d 只猫 / %d 间房\n手动保护: %d 只\n变异口径: %s",
            ah_snap_cats, ah_snap_rooms, ah_cfg.protected_count,
            ah_cfg.no_neg_mut_mode ? "无负面变异Mod(全外观计正向)" : "原版(区分正负变异)");
        ah_ctrl_text(&ah_ui.tab_strat, 25, "shnt", hint);
        ah_ctrl_text(&ah_ui.tab_strat, 26, "b_calc", ah_worker ? "计算中…" : "计算方案");
        ah_ctrl_text(&ah_ui.tab_strat, 27, "b_apply", "一键应用");
        ah_ctrl_text(&ah_ui.tab_strat, 28, "b_undo", "撤销上次");
        ah_ctrl_text(&ah_ui.tab_strat, 29, "b_poop", "仅清大便");
        if (ah_worker) ah_ctrl_fb(&ah_ui.tab_strat, 10, 2);
        if (!ah_plan_ready || ah_worker) ah_ctrl_fb(&ah_ui.tab_strat, 11, 2);
        if ((!ah_tx.undo_furn_ready && !ah_tx.undo_cat_ready) || ah_worker) ah_ctrl_fb(&ah_ui.tab_strat, 12, 2);
    } else if (ah_ui.tab == AH_TAB_PREV) {
        ah_ctrl_hide(&ah_ui.tab_strat);
        ah_ctrl_hide(&ah_ui.tab_cull);
        ah_ctrl_hide(&ah_ui.tab_cats);
        for (int i = 0; i < AH_ROWS_PER_PAGE; i++) ah_ctrl_hide(&ah_ui.cat_rows[i]);

        ah_ctrl_show(&ah_ui.tab_prev, "AHTabPrev", x, y - 98.0 * s, s, 42);
        char sum[180];
        if (ah_plan_ready) {
            int stayed = ah_snap_cats - ah_plan.cat_moves;
            if (stayed < 0) stayed = 0;
            snprintf(sum, sizeof(sum), "方案：家园 %d 只猫（换房 %d / 原地 %d）| 搬家具 %d 件 | 建议淘汰 %d 只",
                ah_snap_cats, ah_plan.cat_moves, stayed, ah_plan.furniture_moves, ah_plan.cull_count);
        } else {
            snprintf(sum, sizeof(sum), "尚未生成方案：请切回「策略配置」点击「计算方案」。");
        }
        ah_ctrl_text(&ah_ui.tab_prev, 0, "psummary", sum);
        ah_ctrl_text(&ah_ui.tab_prev, 1, "p_apply", "一键应用");
        ah_ctrl_text(&ah_ui.tab_prev, 2, "p_hint", "确认分配后点击「一键应用」生效（全程可撤销，不删猫）");
        ah_ctrl_text(&ah_ui.tab_prev, 3, "p_cull", "查看淘汰名单");
        if (!ah_plan_ready || ah_worker) ah_ctrl_fb(&ah_ui.tab_prev, 0, 2);

        for (int i = 0; i < 5; i++) {
            if (!ah_plan_ready || i >= ah_plan.room_count) {
                ah_ctrl_hide(&ah_ui.prev_rows[i]);
                continue;
            }
            const AHRoomPlanSummary* rp = &ah_plan.rooms[i];
            AHControl* row = &ah_ui.prev_rows[i];
            ah_ctrl_show(row, "AHPrevRow", x, y - (138.0 + i * 62.0) * s, s, 42);
            char rlbl[64], title[140], stats[180];
            ah_room_label_zh(rp->name, rlbl);
            snprintf(title, sizeof(title), "%s · %s", rlbl, ah_room_role_label_zh(rp->role, rp->has_chastity));
            snprintf(stats, sizeof(stats),
                "舒适 %.0f→%.0f   刺激 %.0f→%.0f   健康 %.0f→%.0f   变异 %.0f→%.0f   吸引 %.0f→%.0f",
                rp->before_stats[0], rp->after_stats[0],
                rp->before_stats[1], rp->after_stats[1],
                rp->before_stats[2], rp->after_stats[2],
                rp->before_stats[3], rp->after_stats[3],
                rp->before_stats[4], rp->after_stats[4]);
            ah_ctrl_text(row, 0, "r_title", title);
            ah_ctrl_text(row, 1, "r_cats", rp->summary);
            ah_ctrl_text(row, 2, "r_stats", stats);
        }
    } else {
        /* Tab 2 (建议淘汰) or Tab 3 (猫咪保护) */
        ah_ctrl_hide(&ah_ui.tab_strat);
        ah_ctrl_hide(&ah_ui.tab_prev);
        for (int i = 0; i < 5; i++) ah_ctrl_hide(&ah_ui.prev_rows[i]);

        int is_cull = (ah_ui.tab == AH_TAB_CULL);
        AHControl* tab_ctrl = is_cull ? &ah_ui.tab_cull : &ah_ui.tab_cats;
        if (is_cull) {
            ah_ctrl_hide(&ah_ui.tab_cats);
            ah_ctrl_show(&ah_ui.tab_cull, "AHTabCull", x, y - 98.0 * s, s, 42);
        } else {
            ah_ctrl_hide(&ah_ui.tab_cull);
            ah_ctrl_show(&ah_ui.tab_cats, "AHTabCats", x, y - 98.0 * s, s, 42);
        }

        ah_ctrl_text(tab_ctrl, 0, "h_lock", is_cull ? "选" : "锁");
        ah_ctrl_text(tab_ctrl, 1, "h_name", "猫咪 / 性别 / 龄");
        ah_ctrl_text(tab_ctrl, 2, "h_stat", "7数 / 总");
        ah_ctrl_text(tab_ctrl, 3, "h_mut", "变异");
        ah_ctrl_text(tab_ctrl, 4, "h_coi", "近亲");
        ah_ctrl_text(tab_ctrl, 5, "h_note", is_cull ? "建议淘汰理由" : "当前房间 / 保护状态");
        ah_ctrl_text(tab_ctrl, 8, "h_act", "操作");

        /* Gather display list indices */
        int list_idx[AH_MAX_CATS];
        int total_rows = 0;
        if (is_cull) {
            if (ah_plan_ready) {
                for (int i = 0; i < ah_plan.cull_count; i++) list_idx[total_rows++] = i;
            }
        } else {
            for (int i = 0; i < ah_plan.cat_count; i++) {
                if (ah_cat_is_alive_in_house(&ah_plan.cats[i])) list_idx[total_rows++] = i;
            }
        }
        int pages = total_rows ? (total_rows + AH_ROWS_PER_PAGE - 1) / AH_ROWS_PER_PAGE : 1;
        int* cur_page = is_cull ? &ah_ui.page_cull : &ah_ui.page_prot;
        if (*cur_page >= pages) *cur_page = pages - 1;
        if (*cur_page < 0) *cur_page = 0;

        char pg[32];
        snprintf(pg, sizeof(pg), "%d / %d", *cur_page + 1, pages);
        ah_ctrl_text(tab_ctrl, 6, "page", pg);
        ah_ctrl_text(tab_ctrl, 7, "empty",
            total_rows ? "" : (is_cull ? (ah_plan_ready ? "太棒了！当前没有建议扔掉的猫咪。" : "请先在「策略配置」计算方案。") : "家园中暂无可读猫咪数据。"));
        if (*cur_page == 0) ah_ctrl_fb(tab_ctrl, 0, 2);
        if (*cur_page + 1 >= pages) ah_ctrl_fb(tab_ctrl, 1, 2);

        if (is_cull) {
            int all_selected = (ah_plan_ready && ah_plan.cull_count > 0 && ah_ui.cull_sel_count >= ah_plan.cull_count);
            char b_cull_lbl[48];
            if (ah_ui.confirm_multi_cull && ah_ui.cull_sel_count > 0) {
                snprintf(b_cull_lbl, sizeof(b_cull_lbl), "确认舍弃(%d)?", ah_ui.cull_sel_count);
            } else {
                snprintf(b_cull_lbl, sizeof(b_cull_lbl), "舍弃所选(%d)", ah_ui.cull_sel_count);
            }
            ah_ctrl_text(tab_ctrl, 9, "b_selall", all_selected ? "取消全选" : "全选全部");
            ah_ctrl_text(tab_ctrl, 10, "b_prot", "保护所选");
            ah_ctrl_text(tab_ctrl, 11, "b_cull", b_cull_lbl);
            ah_ctrl_text(tab_ctrl, 12, "b_clr", "清空选择");
            if (!ah_plan_ready || ah_plan.cull_count == 0) ah_ctrl_fb(tab_ctrl, 2, 2);
            if (ah_ui.cull_sel_count == 0) {
                ah_ctrl_fb(tab_ctrl, 3, 2);
                ah_ctrl_fb(tab_ctrl, 4, 2);
                ah_ctrl_fb(tab_ctrl, 5, 2);
            }
        } else {
            ah_ctrl_text(tab_ctrl, 9, "c_hint", "点击行可切换手动保护锁定");
        }

        for (int r = 0; r < AH_ROWS_PER_PAGE; r++) {
            int pos = (*cur_page) * AH_ROWS_PER_PAGE + r;
            AHControl* row = &ah_ui.cat_rows[r];
            if (pos >= total_rows) {
                ah_ctrl_hide(row);
                continue;
            }
            ah_ctrl_show(row, "AHCatRow", x, y - (130.0 + r * 39.0) * s, s, 42);
            const AHCatInfo* c = is_cull ? &ah_plan.cats[ah_plan.culls[list_idx[pos]].cat_index]
                                         : &ah_plan.cats[list_idx[pos]];
            const char* sex_s = c->sex == 0 ? "公" : (c->sex == 1 ? "母" : "双");
            char nm[128], st[32], mt[32], co[32], nt[128];
            snprintf(nm, sizeof(nm), "%s %s %d天", c->name, sex_s, c->age);
            snprintf(st, sizeof(st), "%d个7 / %d", ah_cat_sevens(c), ah_cat_base_sum(c));
            snprintf(mt, sizeof(mt), "%d正/%d缺", ah_eff_pos_mut(c, &ah_cfg), c->mut_defect);
            snprintf(co, sizeof(co), "%.2f", c->inbreeding);
            if (is_cull) {
                ah_str_copy(nt, sizeof(nt), ah_plan.culls[list_idx[pos]].reason);
                ah_ctrl_text(row, 0, "lock", ah_cull_is_selected(c->cat_id) ? "X" : "");
                ah_ctrl_text(row, 6, "act", (ah_ui.confirm_single_id == c->cat_id) ? "确认?" : "舍弃");
            } else {
                char rl[64];
                ah_room_label_zh(c->current_room, rl);
                if (c->auto_protect_reason[0]) snprintf(nt, sizeof(nt), "%s [%s]", rl, c->auto_protect_reason);
                else ah_str_copy(nt, sizeof(nt), rl);
                ah_ctrl_text(row, 0, "lock", c->manual_protected ? "锁" : (c->auto_protected ? "保" : ""));
                ah_ctrl_text(row, 6, "act", c->manual_protected ? "解锁" : "锁定");
            }
            ah_ctrl_text(row, 1, "name", nm);
            ah_ctrl_text(row, 2, "stats", st);
            ah_ctrl_text(row, 3, "mut", mt);
            ah_ctrl_text(row, 4, "coi", co);
            ah_ctrl_text(row, 5, "note", nt);
            double pt[2];
            if (ah_ctrl_point(row, pt)) {
                int sub = ah_hit_box(ah_cat_row_boxes, 2, pt);
                if (sub >= 0) ah_ctrl_fb(row, sub, ah_ui_pressed() ? 1 : 0);
            }
        }
    }
}

static inline void ah_ui_update(void* ui) {
    if (!ah_ui_enabled) return;
    void* scene = ah_ptr(ah_ptr(ui, 0x18), 8);
    uint64_t gen = ah_gen(ui);
    if (ah_ui.owner != ui || ah_ui.owner_gen != gen || ah_ui.scene != scene) {
        memset(&ah_ui, 0, sizeof(ah_ui));
        ah_ui.owner = ui;
        ah_ui.scene = scene;
        ah_ui.owner_gen = gen;
        ah_plan_ready = 0;
        ah_snap_loaded = 0;
        ah_tx.cat_queue.active = 0;
        ah_tx.undo_furn_ready = 0;
        ah_tx.undo_cat_ready = 0;
        ah_config_load(ah_mod_root, &ah_cfg);
    }

    if (ah_tx.refresh_pending) {
        ah_byte editing = 0;
        ah_read_bytes((ah_byte*)ui + 0x78, &editing, 1);
        *((ah_byte*)ui + 0x58) = 1;
        if (editing) AH_FN(void(*)(void*, int), AH_RVA_REBUILD_DRAWER)(ui, 0);
        if (--ah_tx.refresh_pending == 0 && ah_tx.verify_pending) {
            int is_undo = (ah_tx.verify_pending == 2);
            ah_tx.verify_pending = 0;
            if (!ah_tx_items_unchanged(is_undo ? ah_tx.before_items : ah_tx.after_items) ||
                !ah_tx_check_grids(!is_undo, 0)) {
                ah_tx.undo_furn_ready = 0;
                ah_set_status("警告：家具校验不一致，已禁用撤销。");
            }
        }
    }

    if (!ah_ui_live()) {
        ah_ctrl_hide(&ah_ui.launcher);
        ah_ui_close();
        return;
    }

    ah_load_initial_snapshot();
    ah_poll_worker();

    int qstate = ah_step_cat_move_queue(scene);
    if (qstate == 2) {
        int stayed = ah_snap_cats - ah_tx.cat_queue.total;
        if (stayed < 0) stayed = 0;
        int moved_ok = ah_tx.cat_queue.done - ah_tx.cat_queue.failed;
        if (ah_tx.cat_queue.show_cull_after && ah_plan.cull_count > 0) {
            ah_ui.tab = AH_TAB_CULL;
            char msg[256];
            snprintf(msg, sizeof(msg),
                "全屋安排完毕！共管理 %d 只猫（已换房 %d/%d 只，原地 %d 只，失败 %d），建议淘汰 %d 只。",
                ah_snap_cats, moved_ok, ah_tx.cat_queue.total, stayed,
                ah_tx.cat_queue.failed, ah_plan.cull_count);
            ah_set_status(msg);
        } else {
            char msg[256];
            snprintf(msg, sizeof(msg),
                "猫咪位置已更新：共管理 %d 只猫（已换房 %d/%d 只，原地 %d 只，失败 %d）。",
                ah_snap_cats, moved_ok, ah_tx.cat_queue.total, stayed, ah_tx.cat_queue.failed);
            ah_set_status(msg);
        }
    }

    void* cam = ah_layer_camera(42);
    ah_byte* t = (ah_byte*)ah_ptr(cam, 0x38);
    if (!t) return;
    double s = fabs(ah_f64(t, 0x98)) * 0.03;
    if (!isfinite(s) || s <= 0.0) return;

    if (!ah_ui.modal) {
        /* Top-center launcher button on HUD layer 42 */
        double lx = ah_f64(t, 0x80) - 75.0 * s;
        double ly = ah_f64(t, 0x88) + 346.0 * s;
        ah_ctrl_show(&ah_ui.launcher, "AHLauncher", lx, ly, s, 42);
        char ltxt[48];
        if (ah_plan_ready && ah_plan.cull_count > 0) snprintf(ltxt, sizeof(ltxt), "全屋统筹(%d)", ah_plan.cull_count);
        else snprintf(ltxt, sizeof(ltxt), "全屋统筹");
        ah_ctrl_text(&ah_ui.launcher, 0, "label", ltxt);
        double lp[2];
        if (ah_ctrl_point(&ah_ui.launcher, lp) && ah_inside(lp, 0, 0, 150, 34)) {
            ah_ctrl_fb(&ah_ui.launcher, 0, ah_ui_pressed() ? 1 : 0);
        }
        ah_ctrl_hide(&ah_ui.shade);
        ah_ctrl_hide(&ah_ui.panel);
        ah_ctrl_hide(&ah_ui.tab_strat);
        ah_ctrl_hide(&ah_ui.tab_prev);
        ah_ctrl_hide(&ah_ui.tab_cull);
        ah_ctrl_hide(&ah_ui.tab_cats);
        for (int i = 0; i < 5; i++) ah_ctrl_hide(&ah_ui.prev_rows[i]);
        for (int i = 0; i < AH_ROWS_PER_PAGE; i++) ah_ctrl_hide(&ah_ui.cat_rows[i]);
        return;
    }

    ah_ctrl_hide(&ah_ui.launcher);
    ah_ctrl_show(&ah_ui.shade, "AHShade", ah_f64(t, 0x80), ah_f64(t, 0x88), s, 41);
    double px = ah_f64(t, 0x80) - 340.0 * s;
    double py = ah_f64(t, 0x88) + 280.0 * s;
    ah_refresh_panel_content(px, py, s);

    /* Hover feedback for active modal overlays */
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid == GetCurrentProcessId()) {
        double p[2];
        if (ah_ctrl_point(&ah_ui.panel, p)) {
            int at = ah_hit_box(ah_panel_boxes, 5, p);
            if (at >= 0) ah_ctrl_fb(&ah_ui.panel, at, ah_ui_pressed() ? 1 : 0);
        }
        if (ah_ui.tab == AH_TAB_STRAT && ah_ctrl_point(&ah_ui.tab_strat, p)) {
            int at = ah_hit_box(ah_strat_boxes, 14, p);
            if (at >= 0) ah_ctrl_fb(&ah_ui.tab_strat, at, ah_ui_pressed() ? 1 : 0);
        } else if (ah_ui.tab == AH_TAB_PREV && ah_ctrl_point(&ah_ui.tab_prev, p)) {
            int at = ah_hit_box(ah_prev_boxes, 2, p);
            if (at >= 0) ah_ctrl_fb(&ah_ui.tab_prev, at, ah_ui_pressed() ? 1 : 0);
        } else if (ah_ui.tab == AH_TAB_CULL && ah_ctrl_point(&ah_ui.tab_cull, p)) {
            int at = ah_hit_box(ah_cull_boxes, 6, p);
            if (at >= 0) {
                int enabled = 1;
                if (at == 0 && ah_ui.page_cull == 0) enabled = 0;
                else if (at == 1) {
                    int pages = ah_plan_ready && ah_plan.cull_count ? (ah_plan.cull_count + AH_ROWS_PER_PAGE - 1) / AH_ROWS_PER_PAGE : 1;
                    if (ah_ui.page_cull + 1 >= pages) enabled = 0;
                } else if (at == 2 && (!ah_plan_ready || ah_plan.cull_count == 0)) enabled = 0;
                else if (at >= 3 && ah_ui.cull_sel_count == 0) enabled = 0;
                if (enabled) ah_ctrl_fb(&ah_ui.tab_cull, at, ah_ui_pressed() ? 1 : 0);
            }
        } else if (ah_ui.tab == AH_TAB_PROT && ah_ctrl_point(&ah_ui.tab_cats, p)) {
            int at = ah_hit_box(ah_cat_boxes, 2, p);
            if (at >= 0) ah_ctrl_fb(&ah_ui.tab_cats, at, ah_ui_pressed() ? 1 : 0);
        }
    }
}

static inline void ah_handle_cat_row_click(int row_idx) {
    int is_cull = (ah_ui.tab == AH_TAB_CULL);
    int64_t cid = 0;
    if (is_cull) {
        int pos = ah_ui.page_cull * AH_ROWS_PER_PAGE + row_idx;
        if (!ah_plan_ready || pos < 0 || pos >= ah_plan.cull_count) return;
        cid = ah_plan.culls[pos].cat_id;
    } else {
        int list_idx[AH_MAX_CATS], total = 0;
        for (int i = 0; i < ah_plan.cat_count; i++) {
            if (ah_cat_is_alive_in_house(&ah_plan.cats[i])) list_idx[total++] = i;
        }
        int pos = ah_ui.page_prot * AH_ROWS_PER_PAGE + row_idx;
        if (pos < 0 || pos >= total) return;
        cid = ah_plan.cats[list_idx[pos]].cat_id;
    }
    if (cid <= 0) return;
    ah_toggle_protected_id(&ah_cfg, cid);
    ah_config_save(ah_mod_root, &ah_cfg);
    if (ah_plan_ready) {
        ah_plan_cats_and_culls(&ah_cfg, &ah_pedigree, &ah_plan);
    } else {
        int clean7 = ah_count_clean_all7(ah_plan.cats, ah_plan.cat_count);
        for (int i = 0; i < ah_plan.cat_count; i++) ah_eval_cat_protection_ctx(&ah_plan.cats[i], &ah_cfg, clean7);
    }
    ah_ui_sound(ah_is_protected_id(&ah_cfg, cid) ? AH_SND_CHECK : AH_SND_UNCHECK);
}

static inline unsigned char ah_ui_input(void* input, void* event) {
    if (!ah_ui_live()) return ah_orig_input(input, event);
    int type = ah_int32(event, 0);
    if (type == 1026 && ah_ui.captured) {
        ah_ui.captured = 0;
        if (ah_ui.modal) return 0;
    }
    if (ah_ui.modal && type >= 768 && type <= 771) {
        if (type == 768 && ah_int32(event, 0x18) == 41 /* ESC */) {
            ah_ui_sound(AH_SND_CLOSE);
            ah_ui_close();
        }
        return 0;
    }
    if (type == 1025) {
        ah_byte btn = 0;
        ah_read_bytes((ah_byte*)event + 0x18, &btn, 1);
        double p[2];
        if (!ah_ui.modal) {
            if (btn == 1 && ah_ctrl_point(&ah_ui.launcher, p) && ah_inside(p, 0, 0, 150, 34)) {
                ah_ui_sound(AH_SND_SELECT);
                ah_ui.modal = 1;
                ah_ui.captured = 1;
                return 0;
            }
            return ah_orig_input(input, event);
        }
        ah_ui.captured = 1;
        if (btn != 1) return 0;

        if (ah_ctrl_point(&ah_ui.panel, p)) {
            int at = ah_hit_box(ah_panel_boxes, 5, p);
            if (at == 0) { ah_ui_sound(AH_SND_CLOSE); ah_ui_close(); return 0; }
            if (at >= 1 && at <= 4) {
                ah_ui_sound(AH_SND_SELECT);
                ah_cull_reset_confirm();
                ah_ui.tab = at - 1;
                return 0;
            }
        }
        if (ah_ui.tab == AH_TAB_STRAT && ah_ctrl_point(&ah_ui.tab_strat, p)) {
            int at = ah_hit_box(ah_strat_boxes, 14, p);
            if (at >= 0 && at < 5) {
                ah_cfg.strategy = at;
                ah_plan_ready = 0;
                ah_config_save(ah_mod_root, &ah_cfg);
                ah_ui_sound(AH_SND_SELECT);
                ah_set_status("策略已切换，请点击「计算方案」。");
            } else if (at >= 5 && at < 10) {
                int k = at - 5;
                int* ptrs[5] = {
                    &ah_cfg.rearrange_furniture, &ah_cfg.rearrange_cats,
                    &ah_cfg.clean_poop_on_apply, &ah_cfg.no_neg_mut_mode, &ah_cfg.include_utilities
                };
                *ptrs[k] = !(*ptrs[k]);
                ah_plan_ready = 0;
                ah_config_save(ah_mod_root, &ah_cfg);
                ah_ui_sound(*ptrs[k] ? AH_SND_CHECK : AH_SND_UNCHECK);
            } else if (at == 10) {
                ah_ui_sound(AH_SND_SELECT);
                ah_start_calculate();
            } else if (at == 11) {
                ah_ui_sound(AH_SND_SELECT);
                ah_execute_apply(ah_ui.owner);
            } else if (at == 12) {
                ah_ui_sound(AH_SND_RESET);
                ah_execute_undo(ah_ui.owner);
            } else if (at == 13) {
                ah_ui_sound(AH_SND_SELECT);
                int cleaned = 0;
                if (ah_clean_all_poop(ah_ui.scene, &cleaned)) {
                    char msg[128];
                    snprintf(msg, sizeof(msg), "全屋大便清理完成：共清除 %d 处。", cleaned);
                    ah_set_status(msg);
                } else {
                    ah_set_status("清理大便失败，请确保没有正在拖动的物品。");
                }
            }
            return 0;
        }
        if (ah_ui.tab == AH_TAB_PREV && ah_ctrl_point(&ah_ui.tab_prev, p)) {
            int at = ah_hit_box(ah_prev_boxes, 2, p);
            if (at == 0) {
                ah_ui_sound(AH_SND_SELECT);
                ah_execute_apply(ah_ui.owner);
            } else if (at == 1) {
                ah_ui_sound(AH_SND_SELECT);
                ah_ui.tab = AH_TAB_CULL;
            }
            return 0;
        }
        if (ah_ui.tab == AH_TAB_CULL) {
            if (ah_ctrl_point(&ah_ui.tab_cull, p)) {
                int at = ah_hit_box(ah_cull_boxes, 6, p);
                if (at == 0 && ah_ui.page_cull > 0) {
                    ah_ui.page_cull--;
                    ah_cull_reset_confirm();
                    ah_ui_sound(AH_SND_SELECT);
                    return 0;
                }
                if (at == 1) {
                    int pages = ah_plan_ready && ah_plan.cull_count ? (ah_plan.cull_count + AH_ROWS_PER_PAGE - 1) / AH_ROWS_PER_PAGE : 1;
                    if (ah_ui.page_cull + 1 < pages) {
                        ah_ui.page_cull++;
                        ah_cull_reset_confirm();
                        ah_ui_sound(AH_SND_SELECT);
                    }
                    return 0;
                }
                if (at == 2 && ah_plan_ready && ah_plan.cull_count > 0) {
                    ah_cull_reset_confirm();
                    if (ah_ui.cull_sel_count >= ah_plan.cull_count) {
                        ah_ui.cull_sel_count = 0;
                        ah_ui_sound(AH_SND_UNCHECK);
                    } else {
                        ah_ui.cull_sel_count = 0;
                        for (int i = 0; i < ah_plan.cull_count && ah_ui.cull_sel_count < AH_MAX_CATS; i++) {
                            ah_ui.cull_sel[ah_ui.cull_sel_count++] = ah_plan.culls[i].cat_id;
                        }
                        ah_ui_sound(AH_SND_CHECK);
                    }
                    return 0;
                }
                if (at == 3 && ah_ui.cull_sel_count > 0) {
                    int added = 0;
                    for (int i = 0; i < ah_ui.cull_sel_count; i++) {
                        if (!ah_is_protected_id(&ah_cfg, ah_ui.cull_sel[i])) {
                            ah_toggle_protected_id(&ah_cfg, ah_ui.cull_sel[i]);
                            added++;
                        }
                    }
                    ah_config_save(ah_mod_root, &ah_cfg);
                    ah_ui.cull_sel_count = 0;
                    ah_cull_reset_confirm();
                    if (ah_plan_ready) ah_plan_cats_and_culls(&ah_cfg, &ah_pedigree, &ah_plan);
                    ah_ui_sound(AH_SND_CHECK);
                    char msg[160];
                    snprintf(msg, sizeof(msg), "已将所选 %d 只猫加入保护名单并移出建议淘汰。", added);
                    ah_set_status(msg);
                    return 0;
                }
                if (at == 4 && ah_ui.cull_sel_count > 0) {
                    if (!ah_ui.confirm_multi_cull) {
                        ah_ui.confirm_multi_cull = 1;
                        ah_ui.confirm_single_id = 0;
                        ah_ui_sound(AH_SND_SELECT);
                        char msg[160];
                        snprintf(msg, sizeof(msg), "再次点击「确认舍弃(%d)?」将永久舍弃所选 %d 只猫（不可撤销）！",
                            ah_ui.cull_sel_count, ah_ui.cull_sel_count);
                        ah_set_status(msg);
                    } else {
                        ah_ui_sound(AH_SND_RESET);
                        ah_discard_selected_cats(ah_ui.cull_sel, ah_ui.cull_sel_count);
                    }
                    return 0;
                }
                if (at == 5 && ah_ui.cull_sel_count > 0) {
                    ah_ui.cull_sel_count = 0;
                    ah_cull_reset_confirm();
                    ah_ui_sound(AH_SND_UNCHECK);
                    return 0;
                }
            }
            for (int r = 0; r < AH_ROWS_PER_PAGE; r++) {
                double rp[2];
                if (ah_ctrl_point(&ah_ui.cat_rows[r], rp)) {
                    int sub = ah_hit_box(ah_cat_row_boxes, 2, rp);
                    if (sub < 0) continue;
                    int pos = ah_ui.page_cull * AH_ROWS_PER_PAGE + r;
                    if (!ah_plan_ready || pos < 0 || pos >= ah_plan.cull_count) return 0;
                    int64_t cid = ah_plan.culls[pos].cat_id;
                    const AHCatInfo* cat = &ah_plan.cats[ah_plan.culls[pos].cat_index];
                    if (sub == 0) {
                        ah_cull_toggle_sel(cid);
                        ah_ui_sound(ah_cull_is_selected(cid) ? AH_SND_CHECK : AH_SND_UNCHECK);
                    } else if (sub == 1) {
                        if (ah_ui.confirm_single_id == cid) {
                            ah_ui_sound(AH_SND_RESET);
                            ah_discard_selected_cats(&cid, 1);
                        } else {
                            ah_ui.confirm_single_id = cid;
                            ah_ui.confirm_multi_cull = 0;
                            ah_ui_sound(AH_SND_SELECT);
                            char msg[160];
                            snprintf(msg, sizeof(msg), "再次点击「确认?」将永久舍弃 %s（不可撤销）！", cat->name);
                            ah_set_status(msg);
                        }
                    }
                    return 0;
                }
            }
        }
        if (ah_ui.tab == AH_TAB_PROT) {
            if (ah_ctrl_point(&ah_ui.tab_cats, p)) {
                int at = ah_hit_box(ah_cat_boxes, 2, p);
                if (at == 0 && ah_ui.page_prot > 0) { ah_ui.page_prot--; ah_ui_sound(AH_SND_SELECT); return 0; }
                if (at == 1) { ah_ui.page_prot++; ah_ui_sound(AH_SND_SELECT); return 0; }
            }
            for (int r = 0; r < AH_ROWS_PER_PAGE; r++) {
                double rp[2];
                if (ah_ctrl_point(&ah_ui.cat_rows[r], rp) && ah_inside(rp, 18, 0, 644, 35)) {
                    ah_handle_cat_row_click(r);
                    return 0;
                }
            }
        }
        return 0;
    }
    if (ah_ui.modal && type >= 1024 && type <= 1027) return 0;
    return ah_orig_input(input, event);
}

static inline unsigned char ah_ui_hit(void* button) {
    if (ah_ui.modal && ah_ui_live()) return 0;
    return ah_orig_hit(button);
}

static inline void ah_ui_hover(void* house) {
    if (ah_ui_live()) {
        if (ah_ui.modal) return;
        double lp[2];
        if (ah_ctrl_point(&ah_ui.launcher, lp) && ah_inside(lp, 0, 0, 150, 34)) return;
    }
    ah_orig_hover(house);
}

#endif
