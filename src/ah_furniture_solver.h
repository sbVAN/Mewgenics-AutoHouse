/* Multi-room furniture layout solver.
 * Geometry and placement search adapted from Auto Furniture (MIT, copyright 2026 anitosq).
 */
#ifndef AH_FURNITURE_SOLVER_H
#define AH_FURNITURE_SOLVER_H

#include "ah_types.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char name[64];
    int width;
    int height;
    int area;
    int role;
    unsigned char base_grid[AH_CELLS]; /* template grid + immovable pieces */
    double base_stats[AH_STATS];       /* base room stats (without movable items) */
    double current_stats[AH_STATS];    /* current stats before rearranging */
    void* live_room;
} AHRoomInput;

typedef struct {
    int count;
    AHItem items[AH_MAX_ITEMS];
    AHShape shapes[AH_MAX_ITEMS];
    unsigned char immovable[AH_MAX_ITEMS]; /* 1 = poop/autofeeder/cannot move */
    int orig_room_idx[AH_MAX_ITEMS];       /* -1 if inventory */
} AHFurniturePool;

typedef struct {
    AHLayout best, trial;
    unsigned char grid[AH_CELLS];
    int order[AH_MAX_ITEMS];
    double priority[AH_MAX_ITEMS];
    double area_divisor[5][AH_MAX_ITEMS];
    volatile long* cancel_flag;
    uint32_t random;
    unsigned iterations;
} AHSearchState;

static inline int ah_stopped(const AHSearchState* s) {
    return s && s->cancel_flag && (*s->cancel_flag != 0);
}

static inline uint32_t ah_rng(AHSearchState* s) {
    uint32_t x = s->random;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return s->random = x ? x : 0x9145ab13u;
}

static inline void ah_sort_doubles(double* v, int n) {
    for (int i = 1; i < n; i++) {
        for (int j = i; j > 0 && v[j] < v[j - 1]; j--) {
            double t = v[j]; v[j] = v[j - 1]; v[j - 1] = t;
        }
    }
}

static inline int ah_within_caps(const AHRoomProblem* p, const double stats[AH_STATS]) {
    for (int i = 0; i < AH_STATS; i++) {
        if ((p->caps & (1u << i)) && stats[i] > p->maximum[i] + 1e-8) return 0;
    }
    return 1;
}

static inline int ah_compare_stats(const AHRoomProblem* p, const double a[AH_STATS], const double b[AH_STATS]) {
    double av[AH_STATS], bv[AH_STATS];
    int n = 0;
    for (int i = 0; i < AH_STATS; i++) if (p->caps & (1u << i)) {
        av[n] = fmax(0.0, a[i] - p->maximum[i]);
        bv[n++] = fmax(0.0, b[i] - p->maximum[i]);
    }
    ah_sort_doubles(av, n); ah_sort_doubles(bv, n);
    for (int i = n - 1; i >= 0; i--) {
        if (fabs(av[i] - bv[i]) > 1e-8) return av[i] < bv[i] ? 1 : -1;
    }
    n = 0;
    for (int i = 0; i < AH_STATS; i++) if ((p->targets & p->selected) & (1u << i)) {
        av[n] = fmax(0.0, p->minimum[i] - a[i]) * p->stat_weight[i];
        bv[n++] = fmax(0.0, p->minimum[i] - b[i]) * p->stat_weight[i];
    }
    ah_sort_doubles(av, n); ah_sort_doubles(bv, n);
    for (int i = n - 1; i >= 0; i--) {
        if (fabs(av[i] - bv[i]) > 1e-8) return av[i] < bv[i] ? 1 : -1;
    }
    double sa = 0.0, sb = 0.0;
    for (int i = 0; i < AH_STATS; i++) if (p->selected & (1u << i)) {
        sa += a[i] * p->stat_weight[i];
        sb += b[i] * p->stat_weight[i];
    }
    if (fabs(sa - sb) > 1e-8) return sa > sb ? 1 : -1;
    return 0;
}

static inline int ah_fits(const AHRoomProblem* p, const unsigned char* grid, const AHShape* s, AHPlacement v) {
    if ((v.sx != 1 && v.sx != -1) || (v.sy != 1 && v.sy != -1)) return 0;
    for (int i = 0; i < s->count; i++) {
        AHCell c = s->cells[i];
        int x = v.x + c.x * v.sx;
        int y = v.y + c.y * v.sy;
        if (x < 0 || x >= p->width || y < 0 || y >= p->height) return 0;
        unsigned char g = grid[y * p->width + x];
        if (g >= 6) return 0;
        if (c.value <= 2 && (g == 1 || g == 2 || g == 5)) return 0;
        if (c.value == 3 && g != 2) return 0;
        if (c.value == 5 && (g == 2 || g == 5)) return 0;
    }
    return 1;
}

static inline void ah_stamp(const AHRoomProblem* p, unsigned char* grid, const AHShape* s, AHPlacement v) {
    for (int i = 0; i < s->count; i++) {
        AHCell c = s->cells[i];
        if (c.value <= 2 || c.value == 5) {
            grid[(v.y + c.y * v.sy) * p->width + v.x + c.x * v.sx] = c.value;
        }
    }
}

static inline int ah_rebuild(const AHRoomProblem* p, AHLayout* layout, unsigned char* grid, int prune) {
    unsigned char done[AH_MAX_ITEMS] = {0};
    int remaining = 0;
    memcpy(grid, p->grid, (size_t)p->width * p->height);
    memcpy(layout->stats, p->base, sizeof(p->base));
    layout->used = 0;
    for (int i = 0; i < p->count; i++) remaining += !!layout->placement[i].used;
    while (remaining) {
        int progress = 0;
        for (int i = 0; i < p->count; i++) {
            if (layout->placement[i].used && !done[i] && ah_fits(p, grid, &p->shape[i], layout->placement[i])) {
                ah_stamp(p, grid, &p->shape[i], layout->placement[i]);
                done[i] = 1;
                remaining--;
                progress++;
                layout->used++;
                for (int j = 0; j < AH_STATS; j++) layout->stats[j] += p->shape[i].stats[j];
            }
        }
        if (!progress) {
            if (!prune) return 0;
            for (int i = 0; i < p->count; i++) if (!done[i]) layout->placement[i].used = 0;
            break;
        }
    }
    return 1;
}

/* Preserve support/overlap dependencies beneath fixed/pinned pieces inside a single room */
static inline void ah_fix_dependencies(const AHRoomProblem* p, const AHLayout* layout, unsigned char fixed[AH_MAX_ITEMS]) {
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; i < p->count; i++) if (fixed[i] && layout->placement[i].used) {
            AHPlacement a = layout->placement[i];
            const AHShape* sa = &p->shape[i];
            for (int j = 0; j < p->count; j++) if (!fixed[j] && layout->placement[j].used) {
                AHPlacement b = layout->placement[j];
                const AHShape* sb = &p->shape[j];
                int needed = 0;
                for (int ca = 0; ca < sa->count && !needed; ca++) {
                    AHCell ac = sa->cells[ca];
                    if (ac.value == 4) continue;
                    int x = a.x + ac.x * a.sx;
                    int y = a.y + ac.y * a.sy;
                    for (int cb = 0; cb < sb->count; cb++) {
                        AHCell bc = sb->cells[cb];
                        if ((ac.value == 3 ? bc.value == 2 : (bc.value <= 2 || bc.value == 5)) &&
                            x == b.x + bc.x * b.sx && y == b.y + bc.y * b.sy) {
                            needed = 1;
                            break;
                        }
                    }
                }
                if (needed) { fixed[j] = 1; changed = 1; }
            }
        }
    }
}

static inline void ah_keep_best(const AHRoomProblem* p, AHSearchState* s) {
    int cmp = ah_compare_stats(p, s->trial.stats, s->best.stats);
    if (cmp > 0 || (cmp == 0 && s->trial.used < s->best.used)) s->best = s->trial;
}

static inline int ah_item_helps_problem(const AHRoomProblem* p, const AHShape* sh, int pass_mode) {
    if (sh->is_fight_idol) return 0;
    if (pass_mode == 1) {
        /* Pass 1: reserve pure-Appeal / pure-Mutation items for rooms that select them */
        if (sh->is_chastity_idol) return p->prefer_chastity;
        double helpful = 0.0;
        for (int j = 0; j < AH_STATS; j++) {
            if (p->selected & (1u << j)) helpful += sh->stats[j] * p->stat_weight[j];
        }
        return helpful > 1e-6;
    }
    /* Pass 2: leftover fill (Appeal / positive stats / utilities), strictly honoring caps */
    if (sh->is_chastity_idol && !p->prefer_chastity) return 0;
    for (int j = 0; j < AH_STATS; j++) {
        if (sh->stats[j] < -1e-6) return 0;
        if ((p->caps & (1u << j)) && sh->stats[j] > 1e-6) {
            /* Let caller check exact cap room headroom */
        }
    }
    double tot = 0.0;
    for (int j = 0; j < AH_STATS; j++) tot += sh->stats[j];
    return sh->utility || tot > 1e-6;
}

static inline void ah_place_room_items(
    const AHRoomProblem* p, AHSearchState* s, int fill_mode,
    const unsigned char* locked_item, const unsigned char* global_used) {
    unsigned evals = 0;
    int progress = 1;
    while (progress) {
        progress = 0;
        for (int at = 0; at < p->count; at++) {
            if (ah_stopped(s)) return;
            int i = s->order[at];
            if (s->trial.placement[i].used) continue;
            if (global_used && global_used[i]) continue;
            if (locked_item && locked_item[i]) continue;
            const AHShape* shape = &p->shape[i];
            if (!ah_item_helps_problem(p, shape, fill_mode ? 2 : 1)) continue;
            if (fill_mode) {
                int safe = 1;
                for (int j = 0; j < AH_STATS; j++) {
                    if ((p->caps & (1u << j)) &&
                        s->trial.stats[j] + shape->stats[j] > p->maximum[j] + 1e-8) {
                        safe = 0;
                    }
                }
                if (!safe) continue;
            } else {
                /* Avoid breaking caps during greedy fill if already at/near cap */
                int breaks_cap = 0;
                for (int j = 0; j < AH_STATS; j++) {
                    if ((p->caps & (1u << j)) &&
                        s->trial.stats[j] <= p->maximum[j] + 1e-8 &&
                        s->trial.stats[j] + shape->stats[j] > p->maximum[j] + 1e-8) {
                        breaks_cap = 1;
                    }
                }
                if (breaks_cap) continue;
            }

            AHPlacement choice = {0};
            unsigned options = 0;
            int flip = (int)(ah_rng(s) % 2u), rev = (int)(ah_rng(s) % 2u);
            for (int orient = 0; orient < 2; orient++) {
                int sx = ((orient + flip) & 1) ? -1 : 1, sy = 1;
                int xmin = -23, xmax = p->width + 22, ymin = -23, ymax = p->height + 22;
                for (int c = 0; c < shape->count; c++) {
                    int dx = shape->cells[c].x * sx, dy = shape->cells[c].y * sy;
                    if (-dx > xmin) xmin = -dx;
                    if (p->width - 1 - dx < xmax) xmax = p->width - 1 - dx;
                    if (-dy > ymin) ymin = -dy;
                    if (p->height - 1 - dy < ymax) ymax = p->height - 1 - dy;
                }
                for (int y = ymin; y <= ymax; y++) {
                    for (int xx = xmin; xx <= xmax; xx++) {
                        if (++evals > 80000u) return;
                        if (!(evals % 256u) && ah_stopped(s)) return;
                        int x = rev ? xmax - (xx - xmin) : xx;
                        AHPlacement v = {x, y, sx, sy, 1};
                        if (!ah_fits(p, s->grid, shape, v)) continue;
                        if (fill_mode) {
                            int overlap = 0;
                            for (int c = 0; c < shape->count; c++) {
                                if (shape->cells[c].value == 5 &&
                                    s->grid[(y + shape->cells[c].y) * p->width + x + shape->cells[c].x * sx] == 1) {
                                    overlap = 1;
                                }
                            }
                            if (overlap) continue;
                        }
                        options++;
                        if (!choice.used || ah_rng(s) % options == 0) choice = v;
                        if (fill_mode || (s->iterations % 3u) == 0) goto placed_one;
                    }
                }
            }
placed_one:
            if (!choice.used) continue;
            s->trial.placement[i] = choice;
            ah_stamp(p, s->grid, shape, choice);
            s->trial.used++;
            progress++;
            for (int j = 0; j < AH_STATS; j++) s->trial.stats[j] += shape->stats[j];
            if (fill_mode) s->best = s->trial;
            else ah_keep_best(p, s);
        }
    }
}

static inline void ah_order_items(AHSearchState* s, int count) {
    int scratch[AH_MAX_ITEMS];
    for (int width = 1; width < count; width *= 2) {
        for (int lo = 0; lo < count; lo += 2 * width) {
            int mid = lo + width < count ? lo + width : count;
            int hi = lo + 2 * width < count ? lo + 2 * width : count;
            int l = lo, r = mid;
            for (int out = lo; out < hi; out++) {
                if (l < mid && (r == hi || s->priority[s->order[l]] >= s->priority[s->order[r]])) {
                    scratch[out] = s->order[l++];
                } else {
                    scratch[out] = s->order[r++];
                }
            }
        }
        memcpy(s->order, scratch, (size_t)count * sizeof(int));
    }
}

static inline void ah_assign_room_roles(int strategy, int room_count, int roles[AH_MAX_ROOMS]) {
    /* Rooms are pre-sorted by usable area descending (r=0 is largest room) */
    for (int i = 0; i < room_count; i++) roles[i] = AH_ROLE_GENERAL;
    if (room_count <= 0) return;

    if (strategy == AH_STRAT_EARLY_ALL7) {
        roles[0] = AH_ROLE_CORE_BREED;
        if (room_count >= 2) roles[1] = AH_ROLE_APPEAL_AUX;
        if (room_count >= 3) roles[2] = AH_ROLE_NURSERY;
        for (int i = 3; i < room_count; i++) roles[i] = AH_ROLE_APPEAL_AUX;
    } else if (strategy == AH_STRAT_SINGLE_WASH) {
        roles[0] = AH_ROLE_CORE_BREED;
        if (room_count >= 2) roles[1] = AH_ROLE_WASH_BREED;
        if (room_count >= 3) roles[2] = AH_ROLE_SINGLE_SEX_STOCK;
        for (int i = 3; i < room_count; i++) roles[i] = AH_ROLE_APPEAL_AUX;
    } else if (strategy == AH_STRAT_TEN_MUT_FACTORY) {
        roles[0] = AH_ROLE_CORE_BREED;
        if (room_count == 2) {
            roles[1] = AH_ROLE_MUTATION_LAB;
        } else if (room_count >= 3) {
            roles[1] = AH_ROLE_WASH_BREED;
            roles[2] = AH_ROLE_MUTATION_LAB;
            if (room_count >= 4) roles[3] = AH_ROLE_SINGLE_SEX_STOCK;
            for (int i = 4; i < room_count; i++) roles[i] = AH_ROLE_APPEAL_AUX;
        }
    } else if (strategy == AH_STRAT_MAX_PASSIVE) {
        roles[0] = AH_ROLE_CORE_BREED;
        if (room_count >= 2) roles[1] = AH_ROLE_WASH_BREED;
        if (room_count >= 3) roles[2] = AH_ROLE_NURSERY;
        for (int i = 3; i < room_count; i++) roles[i] = AH_ROLE_APPEAL_AUX;
    } else { /* AH_STRAT_COMBAT_BALANCED */
        if (room_count == 1) {
            roles[0] = AH_ROLE_CORE_BREED;
        } else {
            roles[0] = AH_ROLE_COMBAT;
            roles[1] = AH_ROLE_CORE_BREED;
            if (room_count >= 3) roles[2] = AH_ROLE_NURSERY;
            for (int i = 3; i < room_count; i++) roles[i] = AH_ROLE_APPEAL_AUX;
        }
    }
}

static inline void ah_configure_room_problem(
    int strategy, int role, const AHRoomInput* room_in, AHRoomProblem* prob) {
    memset(prob, 0, sizeof(*prob));
    prob->width = room_in->width;
    prob->height = room_in->height;
    memcpy(prob->grid, room_in->base_grid, (size_t)room_in->width * room_in->height);
    memcpy(prob->base, room_in->base_stats, sizeof(prob->base));
    for (int j = 0; j < AH_STATS; j++) prob->stat_weight[j] = 1.0;

    /* Stats order: 0=Comfort, 1=Stimulation, 2=Health, 3=Mutation(Evolution), 4=Appeal */
    if (role == AH_ROLE_CORE_BREED) {
        prob->selected = (1u << 0) | (1u << 1) | (1u << 2);
        prob->targets = prob->selected;
        prob->minimum[0] = (strategy == AH_STRAT_SINGLE_WASH || strategy == AH_STRAT_TEN_MUT_FACTORY) ? 12.0 : 10.0;
        prob->minimum[1] = (strategy == AH_STRAT_MAX_PASSIVE) ? 95.0 : 32.0;
        prob->minimum[2] = (strategy == AH_STRAT_EARLY_ALL7 || strategy == AH_STRAT_MAX_PASSIVE) ? 5.0 : 8.0;
        if (strategy == AH_STRAT_MAX_PASSIVE) {
            prob->stat_weight[1] = 2.5;
            prob->stat_weight[0] = 1.2;
        } else {
            prob->stat_weight[0] = 1.3;
            prob->stat_weight[1] = 1.4;
        }
        prob->caps = (1u << 3);
        prob->maximum[3] = (strategy == AH_STRAT_TEN_MUT_FACTORY || strategy == AH_STRAT_MAX_PASSIVE) ? 2.0 : 0.0;
    } else if (role == AH_ROLE_WASH_BREED) {
        prob->selected = (1u << 0) | (1u << 1) | (1u << 2);
        prob->targets = prob->selected;
        prob->minimum[0] = 10.0;
        prob->minimum[1] = 32.0;
        prob->minimum[2] = 8.0;
        prob->caps = (1u << 3);
        prob->maximum[3] = 0.0;
    } else if (role == AH_ROLE_MUTATION_LAB) {
        prob->selected = (1u << 3) | (1u << 2) | (1u << 0);
        prob->targets = prob->selected;
        prob->minimum[0] = 8.0;
        prob->minimum[2] = 10.0;
        prob->minimum[3] = 15.0;
        prob->stat_weight[3] = 2.0;
        prob->prefer_chastity = 1;
    } else if (role == AH_ROLE_SINGLE_SEX_STOCK || role == AH_ROLE_NURSERY) {
        prob->selected = (1u << 2) | (1u << 0) | (1u << 4);
        prob->targets = (1u << 0) | (1u << 2);
        prob->minimum[0] = 10.0;
        prob->minimum[2] = 12.0;
        prob->prefer_chastity = (role == AH_ROLE_SINGLE_SEX_STOCK) ? 1 : 0;
        if (strategy == AH_STRAT_SINGLE_WASH) {
            prob->caps = (1u << 3);
            prob->maximum[3] = 0.0;
        }
    } else if (role == AH_ROLE_COMBAT) {
        prob->selected = (1u << 2) | (1u << 0) | (1u << 1);
        prob->targets = prob->selected;
        prob->minimum[0] = 12.0;
        prob->minimum[1] = 10.0;
        prob->minimum[2] = 15.0;
        prob->stat_weight[2] = 1.6;
        prob->stat_weight[0] = 1.4;
    } else { /* AH_ROLE_APPEAL_AUX / GENERAL */
        prob->selected = (1u << 4) | (1u << 0) | (1u << 2);
        prob->targets = (1u << 0) | (1u << 2) | (1u << 4);
        prob->minimum[0] = 10.0;
        prob->minimum[2] = 8.0;
        prob->minimum[4] = 20.0;
        prob->stat_weight[4] = 1.6;
    }
}

static inline int ah_solve_house_furniture(
    int strategy, int include_utilities,
    AHRoomInput* rooms, int room_count,
    const AHFurniturePool* pool,
    AHItem out_items[AH_MAX_ITEMS],
    double out_room_stats[AH_MAX_ROOMS][AH_STATS],
    volatile long* cancel_flag) {
    if (room_count <= 0 || room_count > AH_MAX_ROOMS || !pool) return 0;

    /* Copy items initially and keep immovable pieces untouched */
    for (int i = 0; i < pool->count; i++) out_items[i] = pool->items[i];

    /* Order rooms by usable floor area descending */
    int r_order[AH_MAX_ROOMS];
    for (int r = 0; r < room_count; r++) r_order[r] = r;
    for (int i = 0; i < room_count - 1; i++) {
        for (int j = i + 1; j < room_count; j++) {
            if (rooms[r_order[j]].area > rooms[r_order[i]].area) {
                int t = r_order[i]; r_order[i] = r_order[j]; r_order[j] = t;
            }
        }
    }
    int roles_sorted[AH_MAX_ROOMS];
    ah_assign_room_roles(strategy, room_count, roles_sorted);
    for (int idx = 0; idx < room_count; idx++) {
        rooms[r_order[idx]].role = roles_sorted[idx];
    }

    /* Map movable items into a compact list */
    int mov_idx[AH_MAX_ITEMS];
    int mov_count = 0;
    for (int i = 0; i < pool->count; i++) {
        if (!pool->immovable[i] && !pool->shapes[i].is_fight_idol) {
            mov_idx[mov_count++] = i;
        }
    }

    AHRoomProblem* probs = (AHRoomProblem*)calloc((size_t)room_count, sizeof(AHRoomProblem));
    AHLayout* layouts = (AHLayout*)calloc((size_t)room_count, sizeof(AHLayout));
    AHSearchState* search = (AHSearchState*)calloc(1, sizeof(AHSearchState));
    if (!probs || !layouts || !search) {
        free(probs); free(layouts); free(search);
        return 0;
    }

    unsigned char global_used[AH_MAX_ITEMS] = {0};
    unsigned char locked_chastity[AH_MAX_ITEMS] = {0};

    /* Configure all room problems */
    for (int idx = 0; idx < room_count; idx++) {
        int r = r_order[idx];
        ah_configure_room_problem(strategy, rooms[r].role, &rooms[r], &probs[r]);
        probs[r].count = mov_count;
        for (int m = 0; m < mov_count; m++) {
            probs[r].shape[m] = pool->shapes[mov_idx[m]];
            probs[r].shape[m].utility = pool->shapes[mov_idx[m]].utility && include_utilities;
        }
        ah_rebuild(&probs[r], &layouts[r], search->grid, 0);
    }

    /* Pre-place Chastity Idols in prefer_chastity rooms first */
    for (int idx = 0; idx < room_count; idx++) {
        int r = r_order[idx];
        if (!probs[r].prefer_chastity) continue;
        for (int m = 0; m < mov_count; m++) {
            if (global_used[m] || !probs[r].shape[m].is_chastity_idol) continue;
            ah_rebuild(&probs[r], &layouts[r], search->grid, 0);
            const AHShape* sh = &probs[r].shape[m];
            for (int y = 0; y < probs[r].height; y++) {
                for (int x = 0; x < probs[r].width; x++) {
                    AHPlacement v = {x, y, 1, 1, 1};
                    if (ah_fits(&probs[r], search->grid, sh, v)) {
                        layouts[r].placement[m] = v;
                        global_used[m] = 1;
                        locked_chastity[m] = 1;
                        ah_rebuild(&probs[r], &layouts[r], search->grid, 0);
                        goto next_chastity_room;
                    }
                }
            }
        }
next_chastity_room:;
    }

    /* Pass 1: Solve rooms in role-priority order */
    for (int idx = 0; idx < room_count; idx++) {
        if (cancel_flag && *cancel_flag) break;
        int r = r_order[idx];
        AHRoomProblem* p = &probs[r];
        memset(search, 0, sizeof(*search));
        search->random = 0x9145ab13u ^ (uint32_t)(idx * 2654435761u);
        search->cancel_flag = cancel_flag;
        for (int ph = 0; ph < 5; ph++) {
            for (int m = 0; m < mov_count; m++) {
                search->area_divisor[ph][m] = pow(fmax(1.0, (double)p->shape[m].solid), 0.3 + ph * 0.2);
            }
        }
        search->best = layouts[r];
        ah_rebuild(p, &search->best, search->grid, 0);

        int max_iters = (room_count <= 2) ? 900 : (room_count <= 4 ? 500 : 350);
        ULONGLONG deadline = GetTickCount64() + (ULONGLONG)(900 / (room_count > 0 ? room_count : 1));
        for (int it = 0; it < max_iters; it++) {
            if (ah_stopped(search) || GetTickCount64() >= deadline) break;
            memset(&search->trial, 0, sizeof(search->trial));
            if (it % 4) {
                search->trial = search->best;
                unsigned remove_pct = 20u + ah_rng(search) % 60u;
                for (int m = 0; m < mov_count; m++) {
                    if (!locked_chastity[m] && (ah_rng(search) % 100u) < remove_pct) {
                        search->trial.placement[m].used = 0;
                    }
                }
            } else {
                for (int m = 0; m < mov_count; m++) {
                    if (locked_chastity[m] && search->best.placement[m].used) {
                        search->trial.placement[m] = search->best.placement[m];
                    }
                }
            }
            if (!ah_rebuild(p, &search->trial, search->grid, 1)) continue;
            ah_keep_best(p, search);
            double w[AH_STATS];
            for (int j = 0; j < AH_STATS; j++) {
                w[j] = (p->selected & (1u << j)) ? p->stat_weight[j] * (0.3 + (ah_rng(search) % 800) / 400.0) : 0.0;
            }
            for (int m = 0; m < mov_count; m++) {
                search->order[m] = m;
                double val = 0.0;
                for (int j = 0; j < AH_STATS; j++) val += p->shape[m].stats[j] * w[j];
                search->priority[m] = (it % 4) ? val / search->area_divisor[it % 5][m] : 0.0;
                search->priority[m] += (ah_rng(search) % 1000) * 0.002;
            }
            ah_order_items(search, mov_count);
            ah_place_room_items(p, search, 0, locked_chastity, global_used);
            search->iterations++;
        }

        layouts[r] = search->best;
        for (int m = 0; m < mov_count; m++) {
            if (layouts[r].placement[m].used) global_used[m] = 1;
        }
    }

    /* Pass 2: Leftover fill (Appeal rooms first, then all others) */
    for (int pass = 0; pass < 2; pass++) {
        for (int idx = 0; idx < room_count; idx++) {
            if (cancel_flag && *cancel_flag) break;
            int r = r_order[idx];
            if (pass == 0 && rooms[r].role != AH_ROLE_APPEAL_AUX && rooms[r].role != AH_ROLE_NURSERY) continue;
            if (pass == 1 && (rooms[r].role == AH_ROLE_APPEAL_AUX || rooms[r].role == AH_ROLE_NURSERY)) continue;
            AHRoomProblem* p = &probs[r];
            memset(search, 0, sizeof(*search));
            search->random = 0x51a7b319u ^ (uint32_t)idx;
            search->cancel_flag = cancel_flag;
            search->best = layouts[r];
            search->trial = layouts[r];
            ah_rebuild(p, &search->trial, search->grid, 0);
            for (int m = 0; m < mov_count; m++) {
                search->order[m] = m;
                double val = 0.0;
                for (int j = 0; j < AH_STATS; j++) val += p->shape[m].stats[j];
                if (p->shape[m].utility) val += 0.5;
                search->priority[m] = val / fmax(1.0, (double)p->shape[m].solid);
            }
            ah_order_items(search, mov_count);
            ah_place_room_items(p, search, 1, locked_chastity, global_used);
            layouts[r] = search->best;
            for (int m = 0; m < mov_count; m++) {
                if (layouts[r].placement[m].used) global_used[m] = 1;
            }
        }
    }

    /* Emit final whole-house item placements and verify every room grid */
    for (int m = 0; m < mov_count; m++) {
        out_items[mov_idx[m]].room[0] = 0;
    }
    for (int i = 0; i < pool->count; i++) {
        if (!pool->immovable[i] && pool->shapes[i].is_fight_idol) {
            out_items[i].room[0] = 0;
        }
    }
    int draw_order = 0;
    for (int i = 0; i < pool->count; i++) {
        if (pool->immovable[i] && out_items[i].room[0]) {
            out_items[i].placement[4] = draw_order++;
        }
    }
    int all_valid = 1;
    for (int r = 0; r < room_count; r++) {
        if (!ah_rebuild(&probs[r], &layouts[r], search->grid, 0)) {
            all_valid = 0;
        }
        memcpy(out_room_stats[r], layouts[r].stats, sizeof(out_room_stats[r]));
        for (int m = 0; m < mov_count; m++) {
            if (layouts[r].placement[m].used) {
                AHItem* it = &out_items[mov_idx[m]];
                ah_str_copy(it->room, sizeof(it->room), rooms[r].name);
                it->placement[0] = layouts[r].placement[m].x;
                it->placement[1] = layouts[r].placement[m].y;
                it->placement[2] = layouts[r].placement[m].sx;
                it->placement[3] = layouts[r].placement[m].sy;
                it->placement[4] = draw_order++;
            }
        }
    }

    free(probs);
    free(layouts);
    free(search);
    return all_valid;
}

#endif
