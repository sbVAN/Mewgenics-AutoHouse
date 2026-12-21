#ifndef AH_TYPES_H
#define AH_TYPES_H

#include <stdint.h>
#include <stddef.h>

#define AH_MAX_ITEMS     2048
#define AH_MAX_ROOMS     32
#define AH_CELLS         4096
#define AH_MAX_CATS      512
#define AH_MAX_PEDIGREE  8192
#define AH_MAX_PAIRS     65536
#define AH_STATS         5
#define AH_ALL_STATS     ((1u << AH_STATS) - 1u)
#define AH_TEXT_BYTES    256
#define AH_ROWS_PER_PAGE 8

#define AH_FLAG_IN_HOUSE     (1ULL << 0)
#define AH_FLAG_RETIRED      (1ULL << 1)
#define AH_FLAG_DEAD         (1ULL << 5)
#define AH_FLAG_DONATED_MASK 0x07F800ULL
#define AH_FLAG_ON_ADVENTURE (1ULL << 19)

enum AHStrategy {
    AH_STRAT_EARLY_ALL7 = 0,
    AH_STRAT_SINGLE_WASH = 1,
    AH_STRAT_TEN_MUT_FACTORY = 2,
    AH_STRAT_MAX_PASSIVE = 3,
    AH_STRAT_COMBAT_BALANCED = 4,
    AH_STRAT_COUNT = 5
};

enum AHRoomRole {
    AH_ROLE_CORE_BREED = 0,
    AH_ROLE_WASH_BREED = 1,
    AH_ROLE_MUTATION_LAB = 2,
    AH_ROLE_SINGLE_SEX_STOCK = 3,
    AH_ROLE_APPEAL_AUX = 4,
    AH_ROLE_NURSERY = 5,
    AH_ROLE_COMBAT = 6,
    AH_ROLE_GENERAL = 7
};

typedef struct {
    uint64_t id;
    uint64_t variant;
    char name[128];
    char room[128];
    int32_t placement[5]; /* x, y, sx, sy, order */
    unsigned char* entry;
} AHItem;

typedef struct {
    unsigned char x, y, value;
} AHCell;

typedef struct {
    AHCell cells[576];
    int count;
    int solid;
    int utility;
    int is_chastity_idol;
    int is_fight_idol;
    double stats[AH_STATS];
} AHShape;

typedef struct {
    int x, y, sx, sy, used;
} AHPlacement;

typedef struct {
    int width, height, count;
    unsigned selected, targets, caps;
    double minimum[AH_STATS], maximum[AH_STATS], base[AH_STATS];
    double stat_weight[AH_STATS];
    int prefer_chastity;
    unsigned char grid[AH_CELLS];
    AHShape shape[AH_MAX_ITEMS];
} AHRoomProblem;

typedef struct {
    AHPlacement placement[AH_MAX_ITEMS];
    double stats[AH_STATS];
    int used;
} AHLayout;

typedef struct {
    int64_t cat_id;
    uint64_t uid;
    char name[96];
    int sex; /* 0=M, 1=F, 2=Both */
    uint64_t flags;
    double libido;
    double sexuality;
    double aggression;
    double inbreeding;
    int base_stats[7];
    int level_stats[7];
    int injury_stats[7];
    int level;
    int birthday;
    int age;
    int adventures_count;
    int mut_total;
    int mut_pos;
    int mut_neg;
    int mut_defect;
    int has_disorder;
    int has_injury;
    int active_skill_count;
    int passive_skill_count;
    int64_t parent_a;
    int64_t parent_b;
    char current_room[64];
    void* live_component;
    int in_house;
    int auto_protected;
    int manual_protected;
    char auto_protect_reason[48];
} AHCatInfo;

typedef struct {
    int64_t cat_id;
    int64_t parent_a;
    int64_t parent_b;
    double coef;
} AHPedigreeEntry;

typedef struct {
    int64_t a;
    int64_t b;
    double coef;
} AHPairCoi;

typedef struct {
    AHPedigreeEntry entries[AH_MAX_PEDIGREE];
    int entry_count;
    AHPairCoi pairs[AH_MAX_PAIRS];
    int pair_count;
} AHPedigreeData;

typedef struct {
    int strategy;
    int rearrange_furniture;
    int rearrange_cats;
    int clean_poop_on_apply;
    int no_neg_mut_mode;
    int include_utilities;
    int64_t protected_ids[AH_MAX_CATS];
    int protected_count;
} AHConfig;

typedef struct {
    int64_t cat_id;
    int cat_index;
    double severity;
    char reason[128];
} AHCullRec;

typedef struct {
    char name[64];
    int width;
    int height;
    int area;
    int role;
    int has_chastity;
    double before_stats[AH_STATS];
    double after_stats[AH_STATS];
    int cat_count;
    char summary[160];
    void* live_room;
} AHRoomPlanSummary;

typedef struct {
    int valid;
    int strategy;
    int room_count;
    AHRoomPlanSummary rooms[AH_MAX_ROOMS];
    int item_count;
    AHItem before_items[AH_MAX_ITEMS];
    AHItem after_items[AH_MAX_ITEMS];
    unsigned char item_is_chastity[AH_MAX_ITEMS];
    int furniture_moves;
    int cat_count;
    AHCatInfo cats[AH_MAX_CATS];
    int cat_target_room[AH_MAX_CATS]; /* index into rooms[], or -1 */
    int cat_moves;
    int cull_count;
    AHCullRec culls[AH_MAX_CATS];
    char error_msg[180];
} AHHousePlan;

static inline void ah_str_copy(char* out, size_t cap, const char* src) {
    if (!cap) return;
    if (!src) { out[0] = 0; return; }
    size_t n = 0;
    while (src[n] && n + 1 < cap) n++;
    /* Avoid splitting a UTF-8 multibyte character */
    while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) n--;
    for (size_t i = 0; i < n; i++) out[i] = src[i];
    out[n] = 0;
}

static inline int ah_is_protected_id(const AHConfig* cfg, int64_t cat_id) {
    if (!cfg) return 0;
    for (int i = 0; i < cfg->protected_count; i++) {
        if (cfg->protected_ids[i] == cat_id) return 1;
    }
    return 0;
}

#endif
