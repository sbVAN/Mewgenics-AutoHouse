#ifndef AH_CAT_PLANNER_H
#define AH_CAT_PLANNER_H

#include "ah_types.h"
#include "ah_sqlite_save.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static inline int ah_cat_sevens(const AHCatInfo* c) {
    int n = 0;
    for (int i = 0; i < 7; i++) if (c->base_stats[i] >= 7) n++;
    return n;
}

static inline int ah_cat_base_sum(const AHCatInfo* c) {
    int s = 0;
    for (int i = 0; i < 7; i++) s += c->base_stats[i];
    return s;
}

static inline int ah_cat_total_sum(const AHCatInfo* c) {
    int s = 0;
    for (int i = 0; i < 7; i++) s += c->base_stats[i] + c->level_stats[i] + c->injury_stats[i];
    return s;
}

static inline int ah_eff_pos_mut(const AHCatInfo* c, const AHConfig* cfg) {
    return (cfg && cfg->no_neg_mut_mode) ? (c->mut_pos + c->mut_neg) : c->mut_pos;
}

static inline int ah_eff_neg_mut(const AHCatInfo* c, const AHConfig* cfg) {
    return (cfg && cfg->no_neg_mut_mode) ? 0 : c->mut_neg;
}

static inline int ah_cat_is_alive_in_house(const AHCatInfo* c) {
    if (!c->in_house) return 0;
    if (c->flags & (AH_FLAG_DEAD | AH_FLAG_DONATED_MASK | AH_FLAG_ON_ADVENTURE)) return 0;
    return 1;
}

static inline int ah_breed_eligible(const AHCatInfo* c) {
    if (!ah_cat_is_alive_in_house(c)) return 0;
    if (c->age < 2) return 0;
    if (c->sexuality >= 0.9) return 0; /* Gay cats do not breed normally */
    return 1;
}

static inline int ah_pair_sex_compatible(const AHCatInfo* a, const AHCatInfo* b) {
    if (!ah_breed_eligible(a) || !ah_breed_eligible(b)) return 0;
    if (a->cat_id == b->cat_id) return 0;
    if (a->sex == 2 || b->sex == 2) return 1;
    return (a->sex == 0 && b->sex == 1) || (a->sex == 1 && b->sex == 0);
}

static inline int ah_is_clean_all7(const AHCatInfo* c) {
    return ah_cat_sevens(c) == 7 && c->sexuality < 0.9 &&
           !c->has_disorder && c->mut_defect == 0 && c->inbreeding < 0.20;
}

static inline int ah_count_clean_all7(const AHCatInfo* cats, int n) {
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        if (ah_cat_is_alive_in_house(&cats[i]) && ah_is_clean_all7(&cats[i])) cnt++;
    }
    return cnt;
}

static inline void ah_eval_cat_protection_ctx(AHCatInfo* c, const AHConfig* cfg, int clean_all7_count) {
    c->auto_protected = 0;
    c->manual_protected = ah_is_protected_id(cfg, c->cat_id);
    c->auto_protect_reason[0] = 0;

    if (c->manual_protected) {
        ah_str_copy(c->auto_protect_reason, sizeof(c->auto_protect_reason), "手动锁定");
    }
    if (ah_cat_sevens(c) == 7 && (clean_all7_count <= 4 || ah_is_clean_all7(c))) {
        c->auto_protected = 1;
        ah_str_copy(c->auto_protect_reason, sizeof(c->auto_protect_reason), "全7核心");
        return;
    }
    if (c->adventures_count >= 1 && c->sexuality < 0.9 && !c->has_disorder && c->mut_defect == 0) {
        c->auto_protected = 1;
        ah_str_copy(c->auto_protect_reason, sizeof(c->auto_protect_reason), "功勋老猫");
        return;
    }
    if (ah_eff_pos_mut(c, cfg) >= 5 && c->mut_defect == 0 && !c->has_disorder && c->sexuality < 0.9) {
        c->auto_protected = 1;
        ah_str_copy(c->auto_protect_reason, sizeof(c->auto_protect_reason), "高变异种猫");
        return;
    }
}

static inline void ah_eval_cat_protection(AHCatInfo* c, const AHConfig* cfg) {
    ah_eval_cat_protection_ctx(c, cfg, 0);
}

static inline double ah_combat_score(const AHCatInfo* c, const AHConfig* cfg) {
    double s = (double)ah_cat_total_sum(c) * 10.0;
    s += (double)ah_cat_sevens(c) * 6.0;
    s += (double)ah_eff_pos_mut(c, cfg) * 4.0;
    s -= (double)ah_eff_neg_mut(c, cfg) * 5.0;
    s -= (double)c->mut_defect * 12.0;
    s += (double)c->active_skill_count * 4.0;
    s += (double)c->passive_skill_count * 6.0;
    if (c->has_disorder) s -= 18.0;
    if (c->has_injury) s -= 10.0;
    return s;
}

typedef struct {
    double score;
    double exp_sevens;
    int union_sevens;
    double coi;
} AHPairEval;

static inline AHPairEval ah_score_pair(
    const AHCatInfo* a, const AHCatInfo* b, double room_stim,
    int strategy, int strict_coi, const AHPedigreeData* ped, const AHConfig* cfg) {
    AHPairEval ev = {-1e9, 0.0, 0, 0.0};
    if (!ah_pair_sex_compatible(a, b)) return ev;

    double stim = room_stim > 0.0 ? room_stim : 0.0;
    double p_high = (1.0 + 0.01 * stim) / (2.0 + 0.01 * stim);

    double exp7 = 0.0;
    int uni7 = 0;
    double exp_sum = 0.0;
    for (int k = 0; k < 7; k++) {
        int sa = a->base_stats[k], sb = b->base_stats[k];
        int hi = sa > sb ? sa : sb;
        int lo = sa < sb ? sa : sb;
        exp_sum += p_high * hi + (1.0 - p_high) * lo;
        if (sa >= 7 || sb >= 7) uni7++;
        if (sa >= 7 && sb >= 7) exp7 += 1.0;
        else if (sa >= 7 || sb >= 7) exp7 += p_high;
    }

    double coi = ah_pair_coi(ped, a->cat_id, b->cat_id);
    ev.exp_sevens = exp7;
    ev.union_sevens = uni7;
    ev.coi = coi;

    if (strict_coi && (strategy == AH_STRAT_SINGLE_WASH || strategy == AH_STRAT_TEN_MUT_FACTORY) && coi >= 0.20) {
        return ev;
    }

    int pos_a = ah_eff_pos_mut(a, cfg), pos_b = ah_eff_pos_mut(b, cfg);
    int neg_a = ah_eff_neg_mut(a, cfg), neg_b = ah_eff_neg_mut(b, cfg);
    double mut_val = (double)(pos_a + pos_b) * p_high;
    int defect_sum = a->mut_defect + b->mut_defect + (a->has_disorder ? 1 : 0) + (b->has_disorder ? 1 : 0);

    double score = exp7 * 30.0 + (double)uni7 * 18.0 + exp_sum * 1.2;

    if (strategy == AH_STRAT_EARLY_ALL7) {
        score = exp7 * 34.0 + (double)uni7 * 24.0 + exp_sum * 1.5;
        if (coi > 0.05) score -= 25.0 * (coi - 0.05);
        if (coi > 0.20) score -= 120.0 * (coi - 0.20);
    } else if (strategy == AH_STRAT_SINGLE_WASH) {
        score = exp7 * 32.0 + (double)uni7 * 18.0 + exp_sum * 1.2;
        if (coi > 0.05) score -= 50.0 * (coi - 0.05);
        if (coi >= 0.20) score -= 400.0;
    } else if (strategy == AH_STRAT_TEN_MUT_FACTORY) {
        int combo_mut = pos_a + pos_b;
        if (combo_mut > 10) combo_mut = 10;
        score = exp7 * 30.0 + (double)uni7 * 14.0 + (double)combo_mut * 8.0 + mut_val * 5.0;
        if (coi > 0.05) score -= 45.0 * (coi - 0.05);
        if (coi >= 0.20) score -= 400.0;
        score -= (double)(neg_a + neg_b) * 8.0;
        score -= (double)defect_sum * 28.0;
    } else if (strategy == AH_STRAT_MAX_PASSIVE) {
        double p_act = fmin(1.0, 0.20 + 0.025 * stim);
        double p_pas = fmin(1.0, 0.05 + 0.010 * stim);
        score = exp7 * 28.0 + (double)uni7 * 14.0 +
                (double)(a->passive_skill_count + b->passive_skill_count) * 18.0 * p_pas +
                (double)(a->active_skill_count + b->active_skill_count) * 6.0 * p_act;
        if (coi > 0.05) score -= 40.0 * (coi - 0.05);
        if (coi >= 0.20) score -= 350.0;
    } else { /* AH_STRAT_COMBAT_BALANCED */
        score = exp7 * 28.0 + (double)uni7 * 16.0 + exp_sum * 1.2 +
                (double)(a->passive_skill_count + b->passive_skill_count) * 5.0 +
                mut_val * 2.5;
        if (coi > 0.05) score -= 40.0 * (coi - 0.05);
        if (coi >= 0.20) score -= 350.0;
    }

    if (strategy != AH_STRAT_TEN_MUT_FACTORY) {
        score -= (double)(neg_a + neg_b) * 4.0 + (double)defect_sum * 16.0;
    }
    if (a->libido < 0.3) score -= 6.0;
    if (b->libido < 0.3) score -= 6.0;
    if (a->age >= 28) score -= 4.0;
    if (b->age >= 28) score -= 4.0;

    ev.score = score;
    return ev;
}

static inline int ah_room_comfort_cap(const double room_stats[AH_STATS]) {
    /* Maintain net comfort >= 6 after crowd penalty (-1 per cat beyond 4) */
    int cap = 4 + (int)floor(room_stats[0] - 6.0);
    if (cap < 2) cap = 2;
    if (cap > 24) cap = 24;
    return cap;
}

static inline const char* ah_role_label_zh(int role) {
    switch (role) {
        case AH_ROLE_CORE_BREED:       return "主繁育房";
        case AH_ROLE_WASH_BREED:       return "洗血房";
        case AH_ROLE_MUTATION_LAB:     return "变异房";
        case AH_ROLE_SINGLE_SEX_STOCK: return "单性别储备";
        case AH_ROLE_APPEAL_AUX:       return "吸引/备用";
        case AH_ROLE_NURSERY:          return "育幼房";
        case AH_ROLE_COMBAT:           return "战斗驻留";
        default:                       return "综合房";
    }
}

static inline const char* ah_room_role_label_zh(int role, int has_chastity) {
    if (role == AH_ROLE_SINGLE_SEX_STOCK && has_chastity) return "禁欲储备";
    return ah_role_label_zh(role);
}

static inline int ah_room_has_chastity(const AHHousePlan* plan, int r_idx) {
    const char* rname = plan->rooms[r_idx].name;
    for (int i = 0; i < plan->item_count; i++) {
        if (!strcmp(plan->after_items[i].room, rname) &&
            (plan->item_is_chastity[i] || !strcmp(plan->after_items[i].name, "special_suppressoridol"))) {
            return 1;
        }
    }
    return 0;
}

static inline void ah_plan_cats_and_culls(
    const AHConfig* cfg, const AHPedigreeData* ped, AHHousePlan* plan) {
    if (!cfg || !plan || plan->room_count <= 0) return;

    int N = plan->cat_count;
    int R = plan->room_count;
    unsigned char assigned[AH_MAX_CATS] = {0};
    int room_cats[AH_MAX_ROOMS][AH_MAX_CATS];
    int room_cap[AH_MAX_ROOMS];

    int clean_all7 = ah_count_clean_all7(plan->cats, N);
    for (int i = 0; i < N; i++) {
        ah_eval_cat_protection_ctx(&plan->cats[i], cfg, clean_all7);
        plan->cat_target_room[i] = -1;
    }
    for (int r = 0; r < R; r++) {
        plan->rooms[r].cat_count = 0;
        plan->rooms[r].has_chastity = ah_room_has_chastity(plan, r);
        room_cap[r] = ah_room_comfort_cap(plan->rooms[r].after_stats);
        ah_str_copy(plan->rooms[r].summary, sizeof(plan->rooms[r].summary), "待分配");
    }

    /* Locate key rooms */
    int r_core = -1, r_wash = -1, r_mut = -1, r_stock = -1, r_nursery = -1, r_combat = -1;
    for (int r = 0; r < R; r++) {
        int role = plan->rooms[r].role;
        if (role == AH_ROLE_CORE_BREED && r_core < 0) r_core = r;
        else if (role == AH_ROLE_WASH_BREED && r_wash < 0) r_wash = r;
        else if (role == AH_ROLE_MUTATION_LAB && r_mut < 0) r_mut = r;
        else if (role == AH_ROLE_SINGLE_SEX_STOCK && r_stock < 0) r_stock = r;
        else if (role == AH_ROLE_NURSERY && r_nursery < 0) r_nursery = r;
        else if (role == AH_ROLE_COMBAT && r_combat < 0) r_combat = r;
    }

    int core_pair_a = -1, core_pair_b = -1;

    /* 1. Core Breeding Room: find best breeding pair (strict COI first, fallback if none) */
    if (r_core >= 0) {
        double stim = plan->rooms[r_core].after_stats[1];
        AHPairEval best_ev = {-1e9, 0.0, 0, 0.0};
        for (int pass = 0; pass < 2 && core_pair_a < 0; pass++) {
            int strict = (pass == 0);
            for (int i = 0; i < N; i++) {
                for (int j = i + 1; j < N; j++) {
                    AHPairEval ev = ah_score_pair(&plan->cats[i], &plan->cats[j], stim, cfg->strategy, strict, ped, cfg);
                    if (ev.score > best_ev.score) {
                        best_ev = ev;
                        core_pair_a = i;
                        core_pair_b = j;
                    }
                }
            }
        }
        if (core_pair_a >= 0 && core_pair_b >= 0) {
            assigned[core_pair_a] = assigned[core_pair_b] = 1;
            plan->cat_target_room[core_pair_a] = r_core;
            plan->cat_target_room[core_pair_b] = r_core;
            room_cats[r_core][plan->rooms[r_core].cat_count++] = core_pair_a;
            room_cats[r_core][plan->rooms[r_core].cat_count++] = core_pair_b;

            /* Optionally add up to 2 extra compatible breeders if ALL cross-pairs stay safe */
            for (int add = 0; add < 2 && plan->rooms[r_core].cat_count < room_cap[r_core]; add++) {
                int best_extra = -1;
                double best_extra_sc = -1e9;
                for (int c = 0; c < N; c++) {
                    if (assigned[c] || !ah_breed_eligible(&plan->cats[c])) continue;
                    int ok = 1;
                    int cross_cnt = 0;
                    double min_cross = 1e9;
                    for (int k = 0; k < plan->rooms[r_core].cat_count; k++) {
                        int existing = room_cats[r_core][k];
                        if (!ah_pair_sex_compatible(&plan->cats[c], &plan->cats[existing])) continue;
                        cross_cnt++;
                        AHPairEval ev = ah_score_pair(&plan->cats[c], &plan->cats[existing], stim, cfg->strategy, 1, ped, cfg);
                        if (ev.score < -1e8 || ev.union_sevens < best_ev.union_sevens) { ok = 0; break; }
                        if (ev.score < min_cross) min_cross = ev.score;
                    }
                    if (ok && cross_cnt > 0 && min_cross >= best_ev.score - 2.0 && min_cross > best_extra_sc) {
                        best_extra_sc = min_cross;
                        best_extra = c;
                    }
                }
                if (best_extra < 0) break;
                assigned[best_extra] = 1;
                plan->cat_target_room[best_extra] = r_core;
                room_cats[r_core][plan->rooms[r_core].cat_count++] = best_extra;
            }

            {
                char sbuf[160];
                snprintf(sbuf, sizeof(sbuf),
                    "%d只 | 核心: %s+%s 预期7=%.1f COI=%.2f",
                    plan->rooms[r_core].cat_count,
                    plan->cats[core_pair_a].name, plan->cats[core_pair_b].name,
                    best_ev.exp_sevens, best_ev.coi);
                ah_str_copy(plan->rooms[r_core].summary, sizeof(plan->rooms[r_core].summary), sbuf);
            }
        }
    }

    /* 2. Wash Breeding Room (单边洗血房): high-value core line cat + unrelated/wild low-COI mate */
    if (r_wash >= 0) {
        double stim = plan->rooms[r_wash].after_stats[1];
        int wa = -1, wb = -1;
        double best_w = -1e9;
        for (int i = 0; i < N; i++) {
            if (assigned[i] || !ah_breed_eligible(&plan->cats[i])) continue;
            for (int j = 0; j < N; j++) {
                if (i == j || assigned[j] || !ah_pair_sex_compatible(&plan->cats[i], &plan->cats[j])) continue;
                double coi = ah_pair_coi(ped, plan->cats[i].cat_id, plan->cats[j].cat_id);
                if (coi >= 0.15) continue;
                int si = ah_cat_sevens(&plan->cats[i]);
                int sj = ah_cat_sevens(&plan->cats[j]);
                int wild_j = (plan->cats[j].parent_a <= 0 && plan->cats[j].parent_b <= 0 && plan->cats[j].inbreeding < 0.05) ? 1 : 0;
                double needs_wash_i = (plan->cats[i].inbreeding >= 0.10) ? 20.0 : 0.0;
                double sc = (double)si * 22.0 + (double)sj * 16.0 + (double)ah_eff_pos_mut(&plan->cats[i], cfg) * 3.0 +
                            (wild_j ? 18.0 : 0.0) + needs_wash_i - coi * 120.0;
                AHPairEval ev = ah_score_pair(&plan->cats[i], &plan->cats[j], stim, AH_STRAT_SINGLE_WASH, 1, ped, cfg);
                sc += ev.exp_sevens * 10.0;
                if (sc > best_w) { best_w = sc; wa = i; wb = j; }
            }
        }
        if (wa >= 0 && wb >= 0) {
            assigned[wa] = assigned[wb] = 1;
            plan->cat_target_room[wa] = r_wash;
            plan->cat_target_room[wb] = r_wash;
            room_cats[r_wash][plan->rooms[r_wash].cat_count++] = wa;
            room_cats[r_wash][plan->rooms[r_wash].cat_count++] = wb;
            double coi = ah_pair_coi(ped, plan->cats[wa].cat_id, plan->cats[wb].cat_id);
            {
                char sbuf[160];
                snprintf(sbuf, sizeof(sbuf),
                    "%d只 | 洗血: %s+%s COI=%.2f",
                    plan->rooms[r_wash].cat_count, plan->cats[wa].name, plan->cats[wb].name, coi);
                ah_str_copy(plan->rooms[r_wash].summary, sizeof(plan->rooms[r_wash].summary), sbuf);
            }
        }
    }

    /* 3. Mutation Lab (10变异房): high-7 cats needing clean mutations (<10 pos or has defect to overwrite) */
    if (r_mut >= 0) {
        int has_chastity = ah_room_has_chastity(plan, r_mut);
        int locked_sex = -1;
        while (plan->rooms[r_mut].cat_count < room_cap[r_mut]) {
            int best = -1;
            double best_sc = -1e9;
            for (int i = 0; i < N; i++) {
                if (assigned[i] || !ah_cat_is_alive_in_house(&plan->cats[i])) continue;
                if (plan->cats[i].age < 2) continue;
                if (!has_chastity && locked_sex >= 0 && plan->cats[i].sex != locked_sex) continue;
                if (!has_chastity && locked_sex < 0 && plan->cats[i].sex == 2) continue;
                int s7 = ah_cat_sevens(&plan->cats[i]);
                int pos = ah_eff_pos_mut(&plan->cats[i], cfg);
                int needs_mut = (pos < 10) || (plan->cats[i].mut_defect > 0);
                if (!needs_mut) continue;
                double sc = (double)s7 * 20.0 + (double)ah_cat_base_sum(&plan->cats[i]) * 0.5 +
                            (double)pos * 2.0 + (plan->cats[i].mut_defect > 0 ? 5.0 : 0.0);
                if (s7 >= 5) sc += 25.0;
                if (sc > best_sc) { best_sc = sc; best = i; }
            }
            if (best < 0 || best_sc < 40.0) break;
            if (!has_chastity && locked_sex < 0) locked_sex = plan->cats[best].sex;
            assigned[best] = 1;
            plan->cat_target_room[best] = r_mut;
            room_cats[r_mut][plan->rooms[r_mut].cat_count++] = best;
        }
        snprintf(plan->rooms[r_mut].summary, sizeof(plan->rooms[r_mut].summary),
            "%d只 | %s", plan->rooms[r_mut].cat_count,
            has_chastity ? "禁欲雕像生效中" : "单性别防乱生");
    }

    /* 4. Combat Room: top 4..6 combat-ready adults */
    if (r_combat >= 0) {
        int target_n = room_cap[r_combat] < 4 ? room_cap[r_combat] : 4;
        for (int k = 0; k < target_n; k++) {
            int best = -1;
            double best_sc = -1e9;
            for (int i = 0; i < N; i++) {
                if (assigned[i] || !ah_cat_is_alive_in_house(&plan->cats[i])) continue;
                if (plan->cats[i].age < 2 || (plan->cats[i].flags & AH_FLAG_RETIRED)) continue;
                double sc = ah_combat_score(&plan->cats[i], cfg);
                if (sc > best_sc) { best_sc = sc; best = i; }
            }
            if (best < 0) break;
            assigned[best] = 1;
            plan->cat_target_room[best] = r_combat;
            room_cats[r_combat][plan->rooms[r_combat].cat_count++] = best;
        }
        snprintf(plan->rooms[r_combat].summary, sizeof(plan->rooms[r_combat].summary),
            "%d只 | 战斗主力驻留", plan->rooms[r_combat].cat_count);
    }

    /* 5. Nursery: separate kittens when a nursery room exists */
    if (r_nursery >= 0) {
        for (int i = 0; i < N; i++) {
            if (assigned[i] || !ah_cat_is_alive_in_house(&plan->cats[i])) continue;
            if (plan->cats[i].age < 2 && plan->rooms[r_nursery].cat_count < room_cap[r_nursery]) {
                assigned[i] = 1;
                plan->cat_target_room[i] = r_nursery;
                room_cats[r_nursery][plan->rooms[r_nursery].cat_count++] = i;
            }
        }
        snprintf(plan->rooms[r_nursery].summary, sizeof(plan->rooms[r_nursery].summary),
            "%d只 | 幼猫护理隔离", plan->rooms[r_nursery].cat_count);
    }

    /* 6. Single-Sex Stock Room: reserve spare breeders without accidental mating */
    if (r_stock >= 0) {
        int has_chastity = ah_room_has_chastity(plan, r_stock);
        int cnt_m = 0, cnt_f = 0;
        for (int i = 0; i < N; i++) {
            if (!assigned[i] && ah_breed_eligible(&plan->cats[i])) {
                if (plan->cats[i].sex == 0) cnt_m++;
                else if (plan->cats[i].sex == 1) cnt_f++;
            }
        }
        int keep_sex = (cnt_m >= cnt_f) ? 0 : 1;
        while (plan->rooms[r_stock].cat_count < room_cap[r_stock]) {
            int best = -1;
            double best_sc = -1e9;
            for (int i = 0; i < N; i++) {
                if (assigned[i] || !ah_cat_is_alive_in_house(&plan->cats[i])) continue;
                if (!has_chastity && plan->cats[i].sex != keep_sex) continue;
                double sc = (double)ah_cat_sevens(&plan->cats[i]) * 20.0 +
                            (double)ah_cat_base_sum(&plan->cats[i]) +
                            (double)ah_eff_pos_mut(&plan->cats[i], cfg) * 3.0;
                if (sc > best_sc) { best_sc = sc; best = i; }
            }
            if (best < 0) break;
            assigned[best] = 1;
            plan->cat_target_room[best] = r_stock;
            room_cats[r_stock][plan->rooms[r_stock].cat_count++] = best;
        }
        snprintf(plan->rooms[r_stock].summary, sizeof(plan->rooms[r_stock].summary),
            "%d只 | %s", plan->rooms[r_stock].cat_count,
            has_chastity ? "禁欲储备库" : (keep_sex == 0 ? "纯公储备库" : "纯母储备库"));
    }

    /* 7. Distribute remaining house cats to non-breeding rooms first, keeping breed rooms uncontaminated */
    for (int i = 0; i < N; i++) {
        if (assigned[i] || !ah_cat_is_alive_in_house(&plan->cats[i])) continue;
        int best_r = -1;
        int best_slack = -999999;
        for (int pass = 0; pass < 3 && best_r < 0; pass++) {
            for (int r = 0; r < R; r++) {
                int role = plan->rooms[r].role;
                if (pass < 2 && (role == AH_ROLE_CORE_BREED || role == AH_ROLE_WASH_BREED ||
                                 role == AH_ROLE_MUTATION_LAB || role == AH_ROLE_SINGLE_SEX_STOCK)) {
                    continue;
                }
                if (pass == 2 && R >= 2 && role == AH_ROLE_CORE_BREED) continue;
                int slack = room_cap[r] - plan->rooms[r].cat_count;
                if (pass == 0 && slack <= 0) continue;
                if (slack > best_slack) {
                    best_slack = slack;
                    best_r = r;
                }
            }
        }
        if (best_r >= 0) {
            assigned[i] = 1;
            plan->cat_target_room[i] = best_r;
            room_cats[best_r][plan->rooms[best_r].cat_count++] = i;
        }
    }

    for (int r = 0; r < R; r++) {
        if (!strcmp(plan->rooms[r].summary, "待分配")) {
            snprintf(plan->rooms[r].summary, sizeof(plan->rooms[r].summary),
                "%d只 | %s", plan->rooms[r].cat_count, ah_room_role_label_zh(plan->rooms[r].role, plan->rooms[r].has_chastity));
        }
    }

    /* Count actual cat moves */
    plan->cat_moves = 0;
    for (int i = 0; i < N; i++) {
        int tr = plan->cat_target_room[i];
        if (tr >= 0 && tr < R && strcmp(plan->cats[i].current_room, plan->rooms[tr].name) != 0) {
            plan->cat_moves++;
        }
    }

    /* 8. Conservative Discard Recommendation Classifier */
    int max_sevens = 0;
    for (int i = 0; i < N; i++) {
        if (!ah_cat_is_alive_in_house(&plan->cats[i])) continue;
        int s7 = ah_cat_sevens(&plan->cats[i]);
        if (s7 > max_sevens) max_sevens = s7;
    }

    /* Identify top 4 non-retired combat cats overall so they are never flagged for discard */
    unsigned char top_combat[AH_MAX_CATS] = {0};
    for (int k = 0; k < 4; k++) {
        int best = -1;
        double best_sc = -1e9;
        for (int i = 0; i < N; i++) {
            if (top_combat[i] || !ah_cat_is_alive_in_house(&plan->cats[i]) ||
                plan->cats[i].age < 2 || (plan->cats[i].flags & AH_FLAG_RETIRED)) continue;
            double sc = ah_combat_score(&plan->cats[i], cfg);
            if (sc > best_sc) { best_sc = sc; best = i; }
        }
        if (best >= 0) top_combat[best] = 1;
    }

    plan->cull_count = 0;
    for (int i = 0; i < N; i++) {
        const AHCatInfo* c = &plan->cats[i];
        if (!ah_cat_is_alive_in_house(c)) continue;
        if (c->auto_protected || c->manual_protected) continue;
        if (c->age < 2) continue;
        if (top_combat[i]) continue;
        int tr = plan->cat_target_room[i];
        if (tr >= 0) {
            int role = plan->rooms[tr].role;
            if (role == AH_ROLE_CORE_BREED || role == AH_ROLE_WASH_BREED || role == AH_ROLE_MUTATION_LAB) {
                continue;
            }
        }

        int s7 = ah_cat_sevens(c);
        int bsum = ah_cat_base_sum(c);
        double min_pair_coi = 1.0;
        int has_mate = 0;
        for (int j = 0; j < N; j++) {
            if (i == j || !ah_pair_sex_compatible(c, &plan->cats[j])) continue;
            has_mate = 1;
            double coi = ah_pair_coi(ped, c->cat_id, plan->cats[j].cat_id);
            if (coi < min_pair_coi) min_pair_coi = coi;
        }

        double inb_limit = (cfg->strategy == AH_STRAT_SINGLE_WASH || cfg->strategy == AH_STRAT_TEN_MUT_FACTORY) ? 0.20 : 0.25;
        int flag_gay = (c->sexuality >= 0.9);
        int flag_inbred = (c->inbreeding >= inb_limit) || (has_mate && min_pair_coi >= 0.20);
        int flag_defect = (c->has_disorder || c->mut_defect > 0);
        int flag_low_stat = ((max_sevens >= 6 && s7 <= 2 && bsum <= 38) ||
                             (max_sevens >= 4 && s7 == 0 && bsum <= 34));
        int flag_old_low_lib = (c->age >= 28 && c->libido < 0.35);
        int flag_aggr = (c->aggression >= 0.85 && s7 < max_sevens - 2);

        if (!flag_gay && !flag_inbred && !flag_defect && !flag_low_stat && !flag_old_low_lib && !flag_aggr) {
            continue;
        }

        double sev = 0.0;
        char reason[128] = {0};
        size_t pos = 0;
        if (flag_gay) {
            sev += 40.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "同性恋");
        }
        if (flag_inbred) {
            sev += 35.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "%s近亲超红线", pos ? "·" : "");
        }
        if (flag_defect) {
            sev += 30.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "%s含疾病/缺陷", pos ? "·" : "");
        }
        if (flag_low_stat) {
            sev += 25.0 + (double)(max_sevens - s7) * 2.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "%s属性落后", pos ? "·" : "");
        }
        if (flag_old_low_lib) {
            sev += 20.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "%s高龄低欲", pos ? "·" : "");
        }
        if (flag_aggr) {
            sev += 15.0;
            pos += (size_t)snprintf(reason + pos, sizeof(reason) - pos, "%s好斗低产", pos ? "·" : "");
        }

        AHCullRec* rec = &plan->culls[plan->cull_count++];
        rec->cat_id = c->cat_id;
        rec->cat_index = i;
        rec->severity = sev;
        ah_str_copy(rec->reason, sizeof(rec->reason), reason);
    }

    /* Sort cull recommendations by severity descending */
    for (int i = 0; i < plan->cull_count - 1; i++) {
        for (int j = i + 1; j < plan->cull_count; j++) {
            if (plan->culls[j].severity > plan->culls[i].severity) {
                AHCullRec tmp = plan->culls[i];
                plan->culls[i] = plan->culls[j];
                plan->culls[j] = tmp;
            }
        }
    }
}

#endif
