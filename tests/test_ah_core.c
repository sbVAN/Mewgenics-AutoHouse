#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/ah_types.h"
#include "../src/ah_config.h"
#include "../src/ah_sqlite_save.h"
#include "../src/ah_furniture_solver.h"
#include "../src/ah_cat_planner.h"

static AHCatInfo make_cat(
    int64_t id, const char* name, int sex, int age,
    const int stats[7], double libido, double sexuality, double aggr,
    double inb, int mut_pos, int mut_neg, int mut_defect,
    int disorder, uint64_t flags, int adv, int pas_skills, const char* room) {
    AHCatInfo c;
    memset(&c, 0, sizeof(c));
    c.cat_id = id;
    c.uid = (uint64_t)id + 1000ULL;
    ah_str_copy(c.name, sizeof(c.name), name);
    c.sex = sex;
    c.age = age;
    memcpy(c.base_stats, stats, sizeof(c.base_stats));
    c.libido = libido;
    c.sexuality = sexuality;
    c.aggression = aggr;
    c.inbreeding = inb;
    c.mut_pos = mut_pos;
    c.mut_neg = mut_neg;
    c.mut_defect = mut_defect;
    c.mut_total = mut_pos + mut_neg + mut_defect;
    c.has_disorder = disorder;
    c.flags = flags | AH_FLAG_IN_HOUSE;
    c.adventures_count = adv;
    c.passive_skill_count = pas_skills;
    c.active_skill_count = 1;
    c.parent_a = -1;
    c.parent_b = -1;
    c.in_house = 1;
    ah_str_copy(c.current_room, sizeof(c.current_room), room);
    return c;
}

static AHShape make_box_shape(int w, int h, double comfort, double stim, double health, double mut, double appeal, int util, int chastity, int fight) {
    AHShape s;
    memset(&s, 0, sizeof(s));
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            s.cells[s.count++] = (AHCell){(unsigned char)x, (unsigned char)y, 1};
            s.solid++;
        }
    }
    s.stats[0] = comfort;
    s.stats[1] = stim;
    s.stats[2] = health;
    s.stats[3] = mut;
    s.stats[4] = appeal;
    s.utility = util;
    s.is_chastity_idol = chastity;
    s.is_fight_idol = fight;
    return s;
}

static void test_real_save(void) {
    const wchar_t* sav = _wgetenv(L"AH_TEST_SAVE");
    if (!sav || !sav[0] || GetFileAttributesW(sav) == INVALID_FILE_ATTRIBUTES) {
        printf("[SKIP] test_real_save: AH_TEST_SAVE not set or not present\n");
        return;
    }
    AHCatInfo* cats = (AHCatInfo*)calloc(AH_MAX_CATS, sizeof(AHCatInfo));
    AHPedigreeData* ped = (AHPedigreeData*)calloc(1, sizeof(AHPedigreeData));
    AHHousePlan* plan = (AHHousePlan*)calloc(1, sizeof(AHHousePlan));
    assert(cats && ped && plan);

    int ccnt = 0, day = 0, matches = 0;
    int ok = ah_load_save_file(sav, NULL, 0, cats, &ccnt, ped, &day, &matches);
    assert(ok == 1);
    assert(day == 25);
    int in_house_cnt = 0;
    for (int i = 0; i < ccnt; i++) if (cats[i].in_house) in_house_cnt++;
    assert(in_house_cnt == 20);
    assert(ped->entry_count == 56);
    assert(ped->pair_count == 210);

    for (int strat = 0; strat < AH_STRAT_COUNT; strat++) {
        AHConfig cfg;
        ah_config_defaults(&cfg);
        cfg.strategy = strat;
        memset(plan, 0, sizeof(*plan));
        plan->strategy = strat;
        plan->room_count = 3;
        const char* rnames[3] = {"Floor1_Large", "Attic", "Floor1_Small"};
        int roles[AH_MAX_ROOMS];
        ah_assign_room_roles(strat, 3, roles);
        for (int r = 0; r < 3; r++) {
            ah_str_copy(plan->rooms[r].name, 64, rnames[r]);
            plan->rooms[r].role = roles[r];
            plan->rooms[r].after_stats[0] = 14.0;
            plan->rooms[r].after_stats[1] = (roles[r] == AH_ROLE_CORE_BREED) ? 34.0 : 12.0;
            plan->rooms[r].after_stats[2] = 12.0;
        }
        plan->cat_count = ccnt;
        memcpy(plan->cats, cats, (size_t)ccnt * sizeof(AHCatInfo));
        ah_plan_cats_and_culls(&cfg, ped, plan);

        /* Verify no living house cat was left unassigned and protected cats are never in cull list */
        for (int i = 0; i < plan->cat_count; i++) {
            if (ah_cat_is_alive_in_house(&plan->cats[i])) {
                assert(plan->cat_target_room[i] >= 0 && plan->cat_target_room[i] < 3);
            }
        }
        for (int c = 0; c < plan->cull_count; c++) {
            const AHCatInfo* ci = &plan->cats[plan->culls[c].cat_index];
            assert(!ci->auto_protected && !ci->manual_protected);
        }
    }

    free(cats); free(ped); free(plan);
    printf("[PASS] test_real_save (day=%d, cats=%d, in_house=%d, ped=%d)\n", day, ccnt, in_house_cnt, 56);
}

static void test_wright_coi_and_wash(void) {
    AHPedigreeData* ped = (AHPedigreeData*)calloc(1, sizeof(AHPedigreeData));
    assert(ped);
    /* Founders: 1, 2, 3, 4 (unrelated) */
    ped->entries[0] = (AHPedigreeEntry){1, -1, -1, 0.0};
    ped->entries[1] = (AHPedigreeEntry){2, -1, -1, 0.0};
    ped->entries[2] = (AHPedigreeEntry){3, -1, -1, 0.0};
    ped->entries[3] = (AHPedigreeEntry){4, -1, -1, 0.0};
    /* Full sibs: 5=(1,2), 6=(1,2) */
    ped->entries[4] = (AHPedigreeEntry){5, 1, 2, 0.0};
    ped->entries[5] = (AHPedigreeEntry){6, 1, 2, 0.0};
    /* Half sib: 7=(1,3) */
    ped->entries[6] = (AHPedigreeEntry){7, 1, 3, 0.0};
    ped->entry_count = 7;

    assert(fabs(ah_pair_coi(ped, 1, 2) - 0.0) < 1e-6);
    assert(fabs(ah_pair_coi(ped, 1, 5) - 0.25) < 1e-6);   /* parent-child */
    assert(fabs(ah_pair_coi(ped, 5, 6) - 0.25) < 1e-6);   /* full-sib */
    assert(fabs(ah_pair_coi(ped, 5, 7) - 0.125) < 1e-6);  /* half-sib */
    assert(fabs(ah_pair_coi(ped, 5, 4) - 0.0) < 1e-6);    /* unrelated */

    /* Verify SINGLE_WASH rejects inbred (5,6) and picks unrelated wash mate (4) */
    AHConfig cfg;
    ah_config_defaults(&cfg);
    cfg.strategy = AH_STRAT_SINGLE_WASH;
    int s7[7] = {7,7,7,7,7,7,7};
    int s4[7] = {7,7,7,7,5,5,5};
    AHCatInfo c5 = make_cat(5, "InbredM", 0, 5, s7, 0.7, 0.05, 0.3, 0.0, 4, 0, 0, 0, 0, 0, 1, "Floor1_Large");
    AHCatInfo c6 = make_cat(6, "InbredF", 1, 5, s7, 0.7, 0.05, 0.3, 0.0, 4, 0, 0, 0, 0, 0, 1, "Floor1_Large");
    AHCatInfo c4 = make_cat(4, "WildF",   1, 4, s4, 0.7, 0.05, 0.3, 0.0, 0, 0, 0, 0, 0, 0, 0, "Floor1_Small");
    AHPairEval bad = ah_score_pair(&c5, &c6, 32.0, AH_STRAT_SINGLE_WASH, 1, ped, &cfg);
    AHPairEval good = ah_score_pair(&c5, &c4, 32.0, AH_STRAT_SINGLE_WASH, 1, ped, &cfg);
    assert(bad.score < -1e8);
    assert(good.score > 0.0);

    free(ped);
    printf("[PASS] test_wright_coi_and_wash\n");
}

static void test_presets_furniture_and_culls(void) {
    AHConfig cfg;
    ah_config_defaults(&cfg);
    cfg.strategy = AH_STRAT_TEN_MUT_FACTORY;
    cfg.no_neg_mut_mode = 1;

    AHRoomInput rooms[4];
    memset(rooms, 0, sizeof(rooms));
    const char* rnames[4] = {"Attic", "Floor1_Large", "Floor1_Small", "Floor2_Small"};
    int rw[4] = {16, 14, 10, 10};
    int rh[4] = {8, 8, 7, 7};
    for (int r = 0; r < 4; r++) {
        ah_str_copy(rooms[r].name, 64, rnames[r]);
        rooms[r].width = rw[r];
        rooms[r].height = rh[r];
        rooms[r].area = rw[r] * rh[r];
    }

    AHFurniturePool* pool = (AHFurniturePool*)calloc(1, sizeof(AHFurniturePool));
    assert(pool);
    int idx = 0;
    /* Chastity Idol + Fight Idol + Stim + Comfort + Health + Mut + Appeal + Utility */
    pool->items[idx].id = idx + 1;
    ah_str_copy(pool->items[idx].name, 128, "special_suppressoridol");
    pool->shapes[idx++] = make_box_shape(2, 2, 5, 0, 0, 0, 0, 0, 1, 0);

    pool->items[idx].id = idx + 1;
    ah_str_copy(pool->items[idx].name, 128, "special_fightidol");
    pool->shapes[idx++] = make_box_shape(2, 2, -5, 0, 0, 0, 0, 0, 0, 1);

    for (int k = 0; k < 10; k++) {
        pool->items[idx].id = idx + 1;
        ah_str_copy(pool->items[idx].name, 128, "stim_chair");
        pool->shapes[idx++] = make_box_shape(2, 2, 2, 8, 1, 0, 0, 0, 0, 0);
    }
    for (int k = 0; k < 6; k++) {
        pool->items[idx].id = idx + 1;
        ah_str_copy(pool->items[idx].name, 128, "comfort_bed");
        pool->shapes[idx++] = make_box_shape(2, 2, 6, 0, 2, 0, 0, 0, 0, 0);
    }
    for (int k = 0; k < 5; k++) {
        pool->items[idx].id = idx + 1;
        ah_str_copy(pool->items[idx].name, 128, "mut_skull");
        pool->shapes[idx++] = make_box_shape(1, 2, 0, 0, 1, 5, 0, 0, 0, 0);
    }
    for (int k = 0; k < 4; k++) {
        pool->items[idx].id = idx + 1;
        ah_str_copy(pool->items[idx].name, 128, "appeal_rug");
        pool->shapes[idx++] = make_box_shape(2, 1, 1, 0, 0, 0, 6, 0, 0, 0);
    }
    pool->count = idx;

    AHHousePlan* plan = (AHHousePlan*)calloc(1, sizeof(AHHousePlan));
    AHPedigreeData* ped = (AHPedigreeData*)calloc(1, sizeof(AHPedigreeData));
    assert(plan && ped);
    double out_stats[AH_MAX_ROOMS][AH_STATS];
    volatile long cancel = 0;

    int f_ok = ah_solve_house_furniture(cfg.strategy, 0, rooms, 4, pool, plan->after_items, out_stats, &cancel);
    assert(f_ok == 1);
    plan->room_count = 4;
    plan->item_count = pool->count;
    for (int r = 0; r < 4; r++) {
        ah_str_copy(plan->rooms[r].name, 64, rooms[r].name);
        plan->rooms[r].role = rooms[r].role;
        memcpy(plan->rooms[r].after_stats, out_stats[r], sizeof(out_stats[r]));
    }

    /* Fight idol must NEVER be placed; Chastity idol must be in MUTATION_LAB (Floor1_Small) */
    for (int i = 0; i < pool->count; i++) {
        if (!strcmp(plan->after_items[i].name, "special_fightidol")) {
            assert(plan->after_items[i].room[0] == 0);
        }
        if (!strcmp(plan->after_items[i].name, "special_suppressoridol")) {
            assert(!strcmp(plan->after_items[i].room, "Floor1_Small"));
        }
    }
    /* Core Breed (Attic) Mut <= 2, Wash Breed (Floor1_Large) Mut <= 0, Mut Lab (Floor1_Small) Mut >= 15 */
    assert(plan->rooms[0].after_stats[3] <= 2.0 + 1e-6);
    assert(plan->rooms[1].after_stats[3] <= 0.0 + 1e-6);
    assert(plan->rooms[2].after_stats[3] >= 15.0 - 1e-6);

    /* Synthetic cats covering All-7, Gay, Retired, Kitten, High-Mut, Low-Stat */
    int s7[7] = {7,7,7,7,7,7,7};
    int s6[7] = {7,7,7,7,7,7,5};
    int s3[7] = {4,4,4,4,4,4,4};
    plan->cats[0] = make_cat(101, "All7_M",   0, 5, s7, 0.8, 0.05, 0.3, 0.0, 4, 2, 0, 0, 0, 0, 2, "Floor2_Small");
    plan->cats[1] = make_cat(102, "All7_F",   1, 5, s7, 0.8, 0.05, 0.3, 0.0, 5, 1, 0, 0, 0, 0, 2, "Floor2_Small");
    plan->cats[2] = make_cat(103, "NeedMut",  0, 4, s7, 0.6, 0.05, 0.3, 0.0, 2, 0, 0, 0, 0, 0, 1, "Attic");
    plan->cats[3] = make_cat(104, "RetiredV", 0, 30, s3, 0.2, 0.05, 0.3, 0.0, 0, 0, 0, 0, AH_FLAG_RETIRED, 2, 0, "Attic");
    plan->cats[4] = make_cat(105, "GayTrash", 0, 6, s3, 0.5, 0.95, 0.4, 0.0, 0, 0, 0, 0, 0, 0, 0, "Attic");
    plan->cats[5] = make_cat(106, "Kitten",   1, 1, s6, 0.5, 0.05, 0.2, 0.0, 1, 0, 0, 0, 0, 0, 0, "Attic");
    plan->cats[6] = make_cat(107, "WashM",    0, 5, s7, 0.7, 0.05, 0.3, 0.25, 4, 1, 0, 0, 0, 0, 1, "Attic");
    plan->cats[7] = make_cat(108, "WashF",    1, 4, s6, 0.7, 0.05, 0.3, 0.0, 1, 1, 0, 0, 0, 0, 1, "Attic");
    plan->cat_count = 8;

    /* Test no_neg_mut_mode toggling */
    assert(ah_eff_pos_mut(&plan->cats[0], &cfg) == 6);
    cfg.no_neg_mut_mode = 0;
    assert(ah_eff_pos_mut(&plan->cats[0], &cfg) == 4);
    assert(ah_eff_neg_mut(&plan->cats[0], &cfg) == 2);
    cfg.no_neg_mut_mode = 1;

    ah_plan_cats_and_culls(&cfg, ped, plan);
    assert(plan->cat_target_room[0] == 0); /* All7_M in Attic (CORE_BREED) */
    assert(plan->cat_target_room[1] == 0); /* All7_F in Attic (CORE_BREED) */
    assert(plan->cat_target_room[2] == 2); /* NeedMut in Floor1_Small (MUTATION_LAB) */
    assert(plan->cats[0].auto_protected == 1);
    assert(plan->cats[3].auto_protected == 1); /* Retired veteran auto-protected */

    /* GayTrash should be in cull list, RetiredV & All7 must NOT be in cull list */
    int found_gay = 0;
    for (int c = 0; c < plan->cull_count; c++) {
        if (plan->culls[c].cat_id == 105) found_gay = 1;
        assert(plan->culls[c].cat_id != 101 && plan->culls[c].cat_id != 102 && plan->culls[c].cat_id != 104);
    }
    assert(found_gay == 1);

    /* Locking GayTrash removes it from cull list */
    ah_toggle_protected_id(&cfg, 105);
    ah_plan_cats_and_culls(&cfg, ped, plan);
    for (int c = 0; c < plan->cull_count; c++) assert(plan->culls[c].cat_id != 105);

    /* Also verify MAX_PASSIVE and COMBAT_BALANCED presets */
    {
        double stats2[AH_MAX_ROOMS][AH_STATS];
        assert(ah_solve_house_furniture(AH_STRAT_MAX_PASSIVE, 0, rooms, 4, pool, plan->after_items, stats2, &cancel) == 1);
        assert(rooms[0].role == AH_ROLE_CORE_BREED && stats2[0][1] >= 80.0);

        assert(ah_solve_house_furniture(AH_STRAT_COMBAT_BALANCED, 0, rooms, 4, pool, plan->after_items, stats2, &cancel) == 1);
        assert(rooms[0].role == AH_ROLE_COMBAT && rooms[1].role == AH_ROLE_CORE_BREED && rooms[2].role == AH_ROLE_NURSERY);
        for (int r = 0; r < 4; r++) {
            plan->rooms[r].role = rooms[r].role;
            memcpy(plan->rooms[r].after_stats, stats2[r], sizeof(stats2[r]));
        }
        ah_plan_cats_and_culls(&cfg, ped, plan);
        assert(plan->cat_target_room[5] == 2); /* Kitten in Nursery */
    }

    free(pool); free(plan); free(ped);
    printf("[PASS] test_presets_furniture_and_culls\n");
}

static void test_config_roundtrip(void) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wchar_t dir[MAX_PATH];
    _snwprintf(dir, MAX_PATH, L"%lsAutoHouseTestCfg", tmp);
    AHConfig a, b;
    ah_config_defaults(&a);
    a.strategy = AH_STRAT_MAX_PASSIVE;
    a.no_neg_mut_mode = 0;
    a.include_utilities = 1;
    ah_toggle_protected_id(&a, 42);
    ah_toggle_protected_id(&a, 99);
    assert(ah_config_save(dir, &a) == 1);
    ah_config_load(dir, &b);
    assert(b.strategy == AH_STRAT_MAX_PASSIVE);
    assert(b.no_neg_mut_mode == 0);
    assert(b.include_utilities == 1);
    assert(b.protected_count == 2);
    assert(ah_is_protected_id(&b, 42) && ah_is_protected_id(&b, 99));
    printf("[PASS] test_config_roundtrip\n");
}

static void test_endgame_all7_and_no_breed_overflow(void) {
    AHConfig cfg;
    ah_config_defaults(&cfg);
    cfg.strategy = AH_STRAT_SINGLE_WASH;
    cfg.no_neg_mut_mode = 1;

    AHHousePlan* plan = (AHHousePlan*)calloc(1, sizeof(AHHousePlan));
    AHPedigreeData* ped = (AHPedigreeData*)calloc(1, sizeof(AHPedigreeData));
    assert(plan && ped);

    plan->room_count = 5;
    const char* rnames[5] = {"Attic", "Floor1_Large", "Floor2_Large", "Floor1_Small", "Floor2_Small"};
    int roles[AH_MAX_ROOMS];
    ah_assign_room_roles(cfg.strategy, 5, roles);
    for (int r = 0; r < 5; r++) {
        ah_str_copy(plan->rooms[r].name, 64, rnames[r]);
        plan->rooms[r].role = roles[r];
        plan->rooms[r].after_stats[0] = 12.0;
        plan->rooms[r].after_stats[1] = (roles[r] == AH_ROLE_CORE_BREED || roles[r] == AH_ROLE_WASH_BREED) ? 34.0 : 8.0;
        plan->rooms[r].after_stats[2] = 10.0;
    }

    int s7[7] = {7,7,7,7,7,7,7};
    int s_low[7] = {4,4,4,4,4,4,4};
    int idx = 0;
    /* 12 clean All-7s (including 6 retired healthy breeders) */
    for (int k = 0; k < 12; k++) {
        uint64_t fl = (k < 6) ? AH_FLAG_RETIRED : 0;
        plan->cats[idx++] = make_cat(200 + k, "CleanAll7", k % 2, 6 + k, s7, 0.7, 0.05, 0.3, 0.0, 2, 0, 0, 0, fl, (k < 6) ? 1 : 0, 1, "Attic");
    }
    /* Assert retired healthy All-7 is breed eligible */
    assert(ah_breed_eligible(&plan->cats[0]) == 1);

    /* 5 gay All-7s */
    for (int k = 0; k < 5; k++) {
        plan->cats[idx++] = make_cat(300 + k, "GayAll7", k % 2, 5, s7, 0.6, 0.95, 0.3, 0.0, 1, 0, 0, 0, 0, 0, 0, "Attic");
    }
    /* 4 severely inbred All-7s (inbreeding 0.25 and 0.35) */
    for (int k = 0; k < 4; k++) {
        plan->cats[idx++] = make_cat(400 + k, "InbAll7", k % 2, 5, s7, 0.6, 0.05, 0.3, (k < 2) ? 0.25 : 0.35, 2, 0, 0, 0, 0, 0, 0, "Floor2_Small");
    }
    /* 2 disordered All-7s */
    for (int k = 0; k < 2; k++) {
        plan->cats[idx++] = make_cat(500 + k, "DisAll7", 2, 4, s7, 0.6, 0.10, 0.3, 0.12, 0, 0, 0, 1, 0, 0, 0, "Attic");
    }
    /* 1 low-stat gay cat */
    plan->cats[idx++] = make_cat(600, "LowGay", 1, 2, s_low, 0.5, 0.98, 0.3, 0.0, 0, 0, 0, 0, 0, 0, 0, "Attic");
    /* 5 kittens */
    for (int k = 0; k < 5; k++) {
        plan->cats[idx++] = make_cat(700 + k, "Kitten", k % 2, 1, s7, 0.5, 0.05, 0.2, 0.0, 2, 0, 0, 0, 0, 0, 0, "Attic");
    }
    /* 6 regular clean All-7 adults */
    for (int k = 0; k < 6; k++) {
        plan->cats[idx++] = make_cat(800 + k, "ExtraAll7", k % 2, 3, s7, 0.7, 0.05, 0.3, 0.02, 1, 0, 0, 0, 0, 0, 0, "Floor1_Small");
    }
    /* Total alive in house = 12 + 5 + 4 + 2 + 1 + 5 + 6 = 35; add 1 dead cat */
    plan->cats[idx++] = make_cat(900, "DeadCat", 1, 12, s7, 0.5, 0.0, 0.3, 0.0, 0, 0, 0, 0, AH_FLAG_DEAD | AH_FLAG_RETIRED, 0, 0, "Floor1_Large");
    plan->cat_count = idx;

    /* Lock one gay cat (300) manually */
    ah_toggle_protected_id(&cfg, 300);

    ah_plan_cats_and_culls(&cfg, ped, plan);

    int alive = 0;
    for (int i = 0; i < plan->cat_count; i++) {
        if (ah_cat_is_alive_in_house(&plan->cats[i])) {
            alive++;
            assert(plan->cat_target_room[i] >= 0 && plan->cat_target_room[i] < 5);
        } else {
            assert(plan->cat_target_room[i] == -1);
        }
    }
    assert(alive == 35);

    /* CORE_BREED (0) and WASH_BREED (1) must never get overflowed */
    assert(plan->rooms[0].cat_count >= 2 && plan->rooms[0].cat_count <= 4);
    assert(plan->rooms[1].cat_count >= 2 && plan->rooms[1].cat_count <= 4);

    /* Cull list must flag gay, inbred, disordered, low-stat cats while sparing locked & clean All-7s */
    assert(plan->cull_count >= 5);
    int found_low_gay = 0, found_inb = 0, found_dis = 0;
    for (int c = 0; c < plan->cull_count; c++) {
        int64_t cid = plan->culls[c].cat_id;
        assert(cid != 300); /* Manually locked */
        assert(cid < 200 || cid > 211); /* Clean All-7s */
        if (cid == 600) found_low_gay = 1;
        if (cid >= 400 && cid <= 403) found_inb = 1;
        if (cid >= 500 && cid <= 501) found_dis = 1;
    }
    assert(found_low_gay && found_inb && found_dis);

    int culls = plan->cull_count;
    free(plan); free(ped);
    printf("[PASS] test_endgame_all7_and_no_breed_overflow (alive=35, culls=%d)\n", culls);
}

static void test_special_furniture_and_chastity_label(void) {
    AHRoomInput* rooms = (AHRoomInput*)calloc(3, sizeof(AHRoomInput));
    AHFurniturePool* pool = (AHFurniturePool*)calloc(1, sizeof(AHFurniturePool));
    AHItem* out_items = (AHItem*)calloc(AH_MAX_ITEMS, sizeof(AHItem));
    AHHousePlan* plan = (AHHousePlan*)calloc(1, sizeof(AHHousePlan));
    AHPedigreeData* ped = (AHPedigreeData*)calloc(1, sizeof(AHPedigreeData));
    assert(rooms && pool && out_items && plan && ped);

    /* 3 rooms under SINGLE_WASH -> CORE_BREED (largest), WASH_BREED (mid), SINGLE_SEX_STOCK (smallest) */
    const char* rnames[3] = {"RoomA", "RoomB", "RoomC"};
    int rw[3] = {10, 9, 8};
    for (int r = 0; r < 3; r++) {
        ah_str_copy(rooms[r].name, sizeof(rooms[r].name), rnames[r]);
        rooms[r].width = rw[r];
        rooms[r].height = 6;
        rooms[r].area = rw[r] * 6;
    }

    /* Item 0: fight idol currently placed in RoomA -> must be stowed (room[0] == 0) */
    pool->items[0].id = 1;
    ah_str_copy(pool->items[0].name, sizeof(pool->items[0].name), "mod_custom_chaos");
    ah_str_copy(pool->items[0].room, sizeof(pool->items[0].room), "RoomA");
    pool->items[0].placement[0] = 1;
    pool->items[0].placement[1] = 1;
    pool->items[0].placement[2] = 1;
    pool->items[0].placement[3] = 1;
    pool->shapes[0] = make_box_shape(1, 1, -5, 0, 0, 0, 0, 0, 0, 1);

    /* Item 1: custom-named breeding-suppression item in inventory -> must land in SINGLE_SEX_STOCK (RoomC) */
    pool->items[1].id = 2;
    ah_str_copy(pool->items[1].name, sizeof(pool->items[1].name), "mod_custom_chastity");
    pool->items[1].room[0] = 0;
    pool->shapes[1] = make_box_shape(1, 1, 5, 0, 0, 0, 0, 0, 1, 0);
    pool->count = 2;

    double out_stats[AH_MAX_ROOMS][AH_STATS];
    memset(out_stats, 0, sizeof(out_stats));
    assert(ah_solve_house_furniture(AH_STRAT_SINGLE_WASH, 1, rooms, 3, pool, out_items, out_stats, NULL) == 1);
    assert(out_items[0].room[0] == 0);
    assert(strcmp(out_items[1].room, "RoomC") == 0);

    /* Verify planner recognizes custom chastity item, allows mixed-sex in stock room, and updates label */
    AHConfig cfg;
    ah_config_defaults(&cfg);
    cfg.strategy = AH_STRAT_SINGLE_WASH;
    plan->room_count = 3;
    for (int r = 0; r < 3; r++) {
        ah_str_copy(plan->rooms[r].name, sizeof(plan->rooms[r].name), rnames[r]);
        plan->rooms[r].role = rooms[r].role;
        memcpy(plan->rooms[r].after_stats, out_stats[r], sizeof(double) * AH_STATS);
        plan->rooms[r].after_stats[0] = 14.0;
    }
    plan->item_count = 2;
    plan->after_items[0] = out_items[0];
    plan->after_items[1] = out_items[1];
    plan->item_is_chastity[0] = 0;
    plan->item_is_chastity[1] = 1;

    int s7[7] = {7, 7, 7, 7, 7, 7, 7};
    int s6[7] = {7, 7, 7, 7, 7, 7, 5};
    int s5[7] = {7, 7, 7, 7, 7, 5, 5};
    /* 2 core All-7s (1M, 1F) + 2 wash cats (1M, 1F) + 2 stock cats (1M, 1F) */
    for (int k = 0; k < 2; k++) {
        plan->cats[k] = make_cat(100 + k, "Core", k % 2, 3, s7, 0.7, 0.05, 0.2, 0.0, 0, 0, 0, 0, 0, 0, 0, "RoomA");
        plan->cats[2 + k] = make_cat(110 + k, "Wash", k % 2, 3, s6, 0.7, 0.05, 0.2, 0.0, 0, 0, 0, 0, 0, 0, 0, "RoomA");
        plan->cats[4 + k] = make_cat(120 + k, "Stock", k % 2, 3, s5, 0.7, 0.05, 0.2, 0.0, 0, 0, 0, 0, 0, 0, 0, "RoomA");
    }
    plan->cat_count = 6;
    ah_plan_cats_and_culls(&cfg, ped, plan);

    assert(plan->rooms[2].role == AH_ROLE_SINGLE_SEX_STOCK);
    assert(plan->rooms[2].has_chastity == 1);
    int stock_m = 0, stock_f = 0;
    for (int k = 0; k < plan->cat_count; k++) {
        if (plan->cat_target_room[k] == 2) {
            if (plan->cats[k].sex == 0) stock_m++;
            else if (plan->cats[k].sex == 1) stock_f++;
        }
    }
    assert(stock_m == 1 && stock_f == 1);
    assert(strcmp(ah_room_role_label_zh(AH_ROLE_SINGLE_SEX_STOCK, 1), "禁欲储备") == 0);
    assert(strcmp(ah_room_role_label_zh(AH_ROLE_SINGLE_SEX_STOCK, 0), "单性别储备") == 0);

    free(rooms); free(pool); free(out_items); free(plan); free(ped);
    printf("[PASS] test_special_furniture_and_chastity_label\n");
}

int main(void) {
    test_config_roundtrip();
    test_wright_coi_and_wash();
    test_presets_furniture_and_culls();
    test_endgame_all7_and_no_breed_overflow();
    test_special_furniture_and_chastity_label();
    test_real_save();
    printf("ALL TESTS PASSED\n");
    return 0;
}
