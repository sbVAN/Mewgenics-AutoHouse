#ifndef AH_SQLITE_SAVE_H
#define AH_SQLITE_SAVE_H

#include "ah_types.h"
#include "ah_lz4.h"
#include "../build/ah_catalog_data.h"
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Dynamic winsqlite3.dll loader (zero external DLL dependencies). */
typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

typedef int (*ah_sqlite3_open_v2_fn)(const char*, sqlite3**, int, const char*);
typedef int (*ah_sqlite3_close_v2_fn)(sqlite3*);
typedef int (*ah_sqlite3_prepare_v2_fn)(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
typedef int (*ah_sqlite3_step_fn)(sqlite3_stmt*);
typedef int (*ah_sqlite3_finalize_fn)(sqlite3_stmt*);
typedef int64_t (*ah_sqlite3_column_int64_fn)(sqlite3_stmt*, int);
typedef const void* (*ah_sqlite3_column_blob_fn)(sqlite3_stmt*, int);
typedef int (*ah_sqlite3_column_bytes_fn)(sqlite3_stmt*, int);
typedef const unsigned char* (*ah_sqlite3_column_text_fn)(sqlite3_stmt*, int);
typedef int (*ah_sqlite3_busy_timeout_fn)(sqlite3*, int);
typedef int (*ah_sqlite3_initialize_fn)(void);

typedef struct {
    HMODULE mod;
    ah_sqlite3_open_v2_fn open_v2;
    ah_sqlite3_close_v2_fn close_v2;
    ah_sqlite3_prepare_v2_fn prepare_v2;
    ah_sqlite3_step_fn step;
    ah_sqlite3_finalize_fn finalize;
    ah_sqlite3_column_int64_fn column_int64;
    ah_sqlite3_column_blob_fn column_blob;
    ah_sqlite3_column_bytes_fn column_bytes;
    ah_sqlite3_column_text_fn column_text;
    ah_sqlite3_busy_timeout_fn busy_timeout;
    ah_sqlite3_initialize_fn initialize;
} AHSqliteApi;

static inline int ah_sqlite_init(AHSqliteApi* api) {
    if (api->mod) return 1;
    HMODULE m = LoadLibraryExW(L"winsqlite3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return 0;
    api->open_v2 = (ah_sqlite3_open_v2_fn)(void*)GetProcAddress(m, "sqlite3_open_v2");
    api->close_v2 = (ah_sqlite3_close_v2_fn)(void*)GetProcAddress(m, "sqlite3_close_v2");
    api->prepare_v2 = (ah_sqlite3_prepare_v2_fn)(void*)GetProcAddress(m, "sqlite3_prepare_v2");
    api->step = (ah_sqlite3_step_fn)(void*)GetProcAddress(m, "sqlite3_step");
    api->finalize = (ah_sqlite3_finalize_fn)(void*)GetProcAddress(m, "sqlite3_finalize");
    api->column_int64 = (ah_sqlite3_column_int64_fn)(void*)GetProcAddress(m, "sqlite3_column_int64");
    api->column_blob = (ah_sqlite3_column_blob_fn)(void*)GetProcAddress(m, "sqlite3_column_blob");
    api->column_bytes = (ah_sqlite3_column_bytes_fn)(void*)GetProcAddress(m, "sqlite3_column_bytes");
    api->column_text = (ah_sqlite3_column_text_fn)(void*)GetProcAddress(m, "sqlite3_column_text");
    api->busy_timeout = (ah_sqlite3_busy_timeout_fn)(void*)GetProcAddress(m, "sqlite3_busy_timeout");
    api->initialize = (ah_sqlite3_initialize_fn)(void*)GetProcAddress(m, "sqlite3_initialize");
    if (!api->open_v2 || !api->close_v2 || !api->prepare_v2 || !api->step ||
        !api->finalize || !api->column_int64 || !api->column_blob ||
        !api->column_bytes || !api->column_text || !api->busy_timeout || !api->initialize) {
        FreeLibrary(m);
        return 0;
    }
    if (api->initialize() != 0) {
        FreeLibrary(m);
        return 0;
    }
    api->mod = m;
    return 1;
}

/* Bounds-checked little-endian cursor */
typedef struct {
    const uint8_t* data;
    size_t size;
    size_t pos;
} AHBinReader;

static inline int ah_r_bytes(AHBinReader* r, void* out, size_t n) {
    if (n > r->size - r->pos) return 0;
    if (out && n) memcpy(out, r->data + r->pos, n);
    r->pos += n;
    return 1;
}
static inline int ah_r_u8(AHBinReader* r, uint8_t* v) { return ah_r_bytes(r, v, 1); }
static inline int ah_r_u32(AHBinReader* r, uint32_t* v) { return ah_r_bytes(r, v, 4); }
static inline int ah_r_i32(AHBinReader* r, int32_t* v) { return ah_r_bytes(r, v, 4); }
static inline int ah_r_u64(AHBinReader* r, uint64_t* v) { return ah_r_bytes(r, v, 8); }
static inline int ah_r_i64(AHBinReader* r, int64_t* v) { return ah_r_bytes(r, v, 8); }
static inline int ah_r_f64(AHBinReader* r, double* v) { return ah_r_bytes(r, v, 8); }

static inline int ah_r_str(AHBinReader* r, char* out, size_t cap) {
    uint64_t len = 0;
    if (!ah_r_u64(r, &len) || len > 1000000ULL || len > r->size - r->pos) return 0;
    if (out && cap) {
        size_t copy = (size_t)len < cap - 1 ? (size_t)len : cap - 1;
        memcpy(out, r->data + r->pos, copy);
        out[copy] = 0;
        while (copy > 0 && ((unsigned char)out[copy] & 0xC0u) == 0x80u) copy--;
        out[copy] = 0;
    }
    r->pos += (size_t)len;
    return 1;
}

static inline int ah_r_u16str_utf8(AHBinReader* r, char* out, size_t cap) {
    uint64_t len = 0;
    if (!ah_r_u64(r, &len) || len > 500000ULL || len * 2ULL > r->size - r->pos) return 0;
    if (out && cap) {
        out[0] = 0;
        if (len > 0) {
            int n = WideCharToMultiByte(CP_UTF8, 0,
                (const wchar_t*)(r->data + r->pos), (int)len,
                out, (int)cap - 1, NULL, NULL);
            if (n >= 0 && (size_t)n < cap) out[n] = 0;
            else out[cap - 1] = 0;
        }
    }
    r->pos += (size_t)len * 2u;
    return 1;
}

static inline int ah_skip_item(AHBinReader* r) {
    uint32_t ver = 0;
    uint8_t has_item = 0;
    if (!ah_r_u32(r, &ver) || !ah_r_u8(r, &has_item)) return 0;
    if (!has_item) return 1;
    if (!ah_r_str(r, NULL, 0) || !ah_r_str(r, NULL, 0)) return 0;
    return ah_r_bytes(r, NULL, 4 + 4 + 4 + 4 + 1 + 1);
}

static inline int ah_parse_cat_blob(
    int64_t cat_id, const uint8_t* blob, size_t blob_len,
    int current_day, AHCatInfo* cat) {
    if (!blob || blob_len < 4 || !cat) return 0;
    uint32_t raw_size = 0;
    memcpy(&raw_size, blob, 4);
    if (raw_size == 0 || raw_size > 262144u) return 0;
    uint8_t* raw = (uint8_t*)malloc(raw_size);
    if (!raw) return 0;
    int dec_ok = ah_lz4_decompress(blob + 4, blob_len - 4, raw, raw_size, raw_size);
    if (!dec_ok) { free(raw); return 0; }

    memset(cat, 0, sizeof(*cat));
    cat->cat_id = cat_id;
    cat->parent_a = -1;
    cat->parent_b = -1;

    AHBinReader r = {raw, raw_size, 0};
    uint32_t ver = 0, sex1 = 0, sex2 = 0, status_cnt = 0;
    int32_t unk_i = 0, cur_hp = 0;
    double pitch = 0;
    double p_arr[8] = {0};
    int32_t app[75] = {0};
    char injury_name[64] = {0};

    if (!ah_r_u32(&r, &ver) || !ah_r_u64(&r, &cat->uid) ||
        !ah_r_u16str_utf8(&r, cat->name, sizeof(cat->name)) ||
        !ah_r_str(&r, NULL, 0) ||
        !ah_r_u32(&r, &sex1) || !ah_r_u32(&r, &sex2) ||
        !ah_r_u64(&r, &cat->flags) ||
        !ah_r_str(&r, NULL, 0) ||
        !ah_r_i32(&r, &unk_i)) {
        free(raw); return 0;
    }
    cat->sex = (int)sex1;
    /* personality: [0]=libido, [1]=sexuality, [2]=lover_uid, [3]=lover_aff, [4]=aggression */
    for (int i = 0; i < 8; i++) {
        if (i == 2 || i == 5) {
            int64_t tmp = 0;
            if (!ah_r_i64(&r, &tmp)) { free(raw); return 0; }
            p_arr[i] = (double)tmp;
        } else {
            if (!ah_r_f64(&r, &p_arr[i])) { free(raw); return 0; }
        }
    }
    cat->libido = isfinite(p_arr[0]) ? p_arr[0] : 0.5;
    cat->sexuality = isfinite(p_arr[1]) ? p_arr[1] : 0.05;
    cat->aggression = isfinite(p_arr[4]) ? p_arr[4] : 0.5;

    for (int i = 0; i < 75; i++) {
        if (!ah_r_i32(&r, &app[i])) { free(raw); return 0; }
    }
    if (!ah_r_str(&r, NULL, 0) || !ah_r_f64(&r, &pitch)) { free(raw); return 0; }
    for (int i = 0; i < 7; i++) { int32_t v = 0; if (!ah_r_i32(&r, &v)) { free(raw); return 0; } cat->base_stats[i] = v; }
    for (int i = 0; i < 7; i++) { int32_t v = 0; if (!ah_r_i32(&r, &v)) { free(raw); return 0; } cat->level_stats[i] = v; }
    for (int i = 0; i < 7; i++) { int32_t v = 0; if (!ah_r_i32(&r, &v)) { free(raw); return 0; } cat->injury_stats[i] = v; if (v != 0) cat->has_injury = 1; }
    if (!ah_r_str(&r, injury_name, sizeof(injury_name)) ||
        !ah_r_i32(&r, &cur_hp) ||
        !ah_r_bytes(&r, NULL, 6) ||
        !ah_r_u32(&r, &status_cnt)) {
        free(raw); return 0;
    }
    if (_stricmp(injury_name, "none") != 0 && injury_name[0] != 0) cat->has_injury = 1;
    if (status_cnt > 1024u) { free(raw); return 0; }
    for (uint32_t i = 0; i < status_cnt; i++) {
        int32_t sv = 0;
        if (!ah_r_str(&r, NULL, 0) || !ah_r_i32(&r, &sv)) { free(raw); return 0; }
    }
    for (int i = 0; i < 10; i++) {
        char ab[64] = {0};
        if (!ah_r_str(&r, ab, sizeof(ab))) { free(raw); return 0; }
        if (i >= 2 && ab[0] && strcmp(ab, "None") != 0) cat->active_skill_count++;
    }
    for (int i = 0; i < 4; i++) {
        char pas[64] = {0};
        int32_t tier = 0;
        if (!ah_r_str(&r, pas, sizeof(pas)) || !ah_r_i32(&r, &tier)) { free(raw); return 0; }
        if (pas[0] && strcmp(pas, "None") != 0) {
            if (i < 2) cat->passive_skill_count++;
            else cat->has_disorder = 1;
        }
    }
    for (int i = 0; i < 5; i++) {
        if (!ah_skip_item(&r)) { free(raw); return 0; }
    }
    if (!ah_r_str(&r, NULL, 0)) { free(raw); return 0; }
    size_t tail_rem = r.size - r.pos;
    if (tail_rem >= 50u) {
        const uint8_t* tail = r.data + r.pos;
        int32_t lvl = 0;
        double inb = 0.0;
        int64_t bday = 0, dday = -1;
        memcpy(&lvl, tail + 0, 4);
        memcpy(&inb, tail + 4, 8);
        memcpy(&bday, tail + 12, 8);
        memcpy(&dday, tail + 20, 8);
        cat->level = lvl;
        cat->inbreeding = isfinite(inb) ? inb : 0.0;
        cat->birthday = (int)bday;
        cat->age = current_day - cat->birthday;
        cat->adventures_count = (int)tail[48];
        if (dday != -1) cat->flags |= AH_FLAG_DEAD;
    }

    /* Classify mutations across texture (cat=8) and 14 BODY_SLOTS */
    static const uint8_t slot_cats[14] = {
        0, 1, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6, 7
    };
    if (app[0] >= 300 || app[0] < 0) {
        int neg = 0, def = 0;
        ah_lookup_mutation(8, app[0], &neg, &def);
        cat->mut_total++;
        if (def) cat->mut_defect++;
        else if (neg) cat->mut_neg++;
        else cat->mut_pos++;
    }
    for (int i = 0; i < 14; i++) {
        int32_t part_id = app[3 + 5 * i];
        if (part_id >= 300 || part_id < 0) {
            int neg = 0, def = 0;
            ah_lookup_mutation(slot_cats[i], part_id, &neg, &def);
            cat->mut_total++;
            if (def) cat->mut_defect++;
            else if (neg) cat->mut_neg++;
            else cat->mut_pos++;
        }
    }

    free(raw);
    return 1;
}

typedef struct {
    size_t controls, data, next;
    uint64_t size, capacity;
} AHSwissTable;

static inline int ah_read_swiss_table(
    const uint8_t* blob, size_t len, size_t off, size_t row_size, AHSwissTable* t) {
    if (off > len || len - off < 16) return 0;
    uint64_t first = 0;
    memcpy(&first, blob + off, 8);
    int versioned = first >= 0xfffffffffffffff5ULL;
    size_t hdr = versioned ? 24u : 16u;
    if (len - off < hdr) return 0;
    uint64_t sz = 0, cap = 0;
    memcpy(&sz, blob + off + (versioned ? 8u : 0u), 8);
    memcpy(&cap, blob + off + (versioned ? 16u : 8u), 8);
    if (cap > 1000000ULL || sz > cap) return 0;
    size_t controls = off + hdr;
    size_t ctrl_sz = (size_t)cap + 17u;
    if (controls > len || ctrl_sz > len - controls) return 0;
    size_t data = controls + ctrl_sz;
    if (cap > (SIZE_MAX - 8u) / row_size) return 0;
    size_t data_bytes = (size_t)cap * row_size + 8u;
    if (data > len || data_bytes > len - data) return 0;
    t->controls = controls;
    t->data = data;
    t->next = data + data_bytes;
    t->size = sz;
    t->capacity = cap;
    return 1;
}

static inline int ah_parse_pedigree(const uint8_t* blob, size_t len, AHPedigreeData* ped) {
    if (!ped) return 0;
    memset(ped, 0, sizeof(*ped));
    if (!blob || len < 24) return 0;
    AHSwissTable t1, t2;
    if (!ah_read_swiss_table(blob, len, 0, 32u, &t1)) return 0;
    for (uint64_t i = 0; i < t1.capacity; i++) {
        if (blob[t1.controls + i] <= 0x7fu) {
            const uint8_t* row = blob + t1.data + i * 32u;
            int64_t cid = 0, pa = -1, pb = -1;
            double coef = 0.0;
            memcpy(&cid, row, 8);
            memcpy(&pa, row + 8, 8);
            memcpy(&pb, row + 16, 8);
            memcpy(&coef, row + 24, 8);
            if (cid > 0 && ped->entry_count < AH_MAX_PEDIGREE) {
                AHPedigreeEntry* e = &ped->entries[ped->entry_count++];
                e->cat_id = cid;
                e->parent_a = pa > 0 ? pa : -1;
                e->parent_b = pb > 0 ? pb : -1;
                e->coef = isfinite(coef) ? coef : 0.0;
            }
        }
    }
    if (!ah_read_swiss_table(blob, len, t1.next, 24u, &t2)) return 1;
    for (uint64_t i = 0; i < t2.capacity; i++) {
        if (blob[t2.controls + i] <= 0x7fu) {
            const uint8_t* row = blob + t2.data + i * 24u;
            int64_t a = 0, b = 0;
            double coef = 0.0;
            memcpy(&a, row, 8);
            memcpy(&b, row + 8, 8);
            memcpy(&coef, row + 16, 8);
            if (a > 0 && b > 0 && isfinite(coef) && coef >= 0.0 && ped->pair_count < AH_MAX_PAIRS) {
                AHPairCoi* p = &ped->pairs[ped->pair_count++];
                p->a = a < b ? a : b;
                p->b = a < b ? b : a;
                p->coef = coef;
            }
        }
    }
    return 1;
}

static inline const AHPedigreeEntry* ah_find_ped_entry(const AHPedigreeData* ped, int64_t cat_id) {
    if (!ped || cat_id <= 0) return NULL;
    for (int i = 0; i < ped->entry_count; i++) {
        if (ped->entries[i].cat_id == cat_id) return &ped->entries[i];
    }
    return NULL;
}

static inline int ah_ped_gen(const AHPedigreeData* ped, int64_t cat_id, int depth) {
    if (cat_id <= 0 || depth <= 0) return 0;
    const AHPedigreeEntry* e = ah_find_ped_entry(ped, cat_id);
    if (!e || (e->parent_a <= 0 && e->parent_b <= 0)) return 0;
    int ga = e->parent_a > 0 ? ah_ped_gen(ped, e->parent_a, depth - 1) : -1;
    int gb = e->parent_b > 0 ? ah_ped_gen(ped, e->parent_b, depth - 1) : -1;
    return 1 + (ga > gb ? ga : gb);
}

static inline double ah_kinship_rec(const AHPedigreeData* ped, int64_t u, int64_t v, int depth) {
    if (u <= 0 || v <= 0 || depth <= 0) return 0.0;
    if (u == v) {
        const AHPedigreeEntry* eu = ah_find_ped_entry(ped, u);
        double fu = 0.0;
        if (eu) {
            if (eu->coef > 0.0) fu = eu->coef;
            else if (eu->parent_a > 0 && eu->parent_b > 0) {
                fu = ah_kinship_rec(ped, eu->parent_a, eu->parent_b, depth - 1);
            }
        }
        return 0.5 * (1.0 + fu);
    }
    int gu = ah_ped_gen(ped, u, 8);
    int gv = ah_ped_gen(ped, v, 8);
    if (gu < gv || (gu == gv && u < v)) {
        int64_t t = u; u = v; v = t;
    }
    const AHPedigreeEntry* eu = ah_find_ped_entry(ped, u);
    if (!eu || (eu->parent_a <= 0 && eu->parent_b <= 0)) return 0.0;
    double ka = eu->parent_a > 0 ? ah_kinship_rec(ped, eu->parent_a, v, depth - 1) : 0.0;
    double kb = eu->parent_b > 0 ? ah_kinship_rec(ped, eu->parent_b, v, depth - 1) : 0.0;
    return 0.5 * (ka + kb);
}

/* Returns expected offspring COI for mating (a, b): cached pair table first, else Wright's kinship. */
static inline double ah_pair_coi(const AHPedigreeData* ped, int64_t a, int64_t b) {
    if (!ped || a <= 0 || b <= 0 || a == b) return 0.0;
    int64_t lo = a < b ? a : b;
    int64_t hi = a < b ? b : a;
    for (int i = 0; i < ped->pair_count; i++) {
        if (ped->pairs[i].a == lo && ped->pairs[i].b == hi) return ped->pairs[i].coef;
    }
    return ah_kinship_rec(ped, a, b, 8);
}

static inline int ah_parse_house_state_rooms(
    const uint8_t* blob, size_t len,
    int64_t* cat_keys, char rooms[][64], int max_cats, int* out_count) {
    *out_count = 0;
    if (!blob || len < 8) return 0;
    AHBinReader r = {blob, len, 0};
    uint32_t ver = 0, cnt = 0;
    if (!ah_r_u32(&r, &ver) || !ah_r_u32(&r, &cnt)) return 0;
    if (cnt > (uint32_t)max_cats) cnt = (uint32_t)max_cats;
    for (uint32_t i = 0; i < cnt; i++) {
        uint64_t ck = 0;
        double x = 0, y = 0, z = 0;
        char rm[64] = {0};
        if (!ah_r_u64(&r, &ck) || !ah_r_str(&r, rm, sizeof(rm)) ||
            !ah_r_f64(&r, &x) || !ah_r_f64(&r, &y) || !ah_r_f64(&r, &z)) break;
        cat_keys[*out_count] = (int64_t)ck;
        ah_str_copy(rooms[*out_count], 64, rm);
        (*out_count)++;
    }
    return 1;
}

static inline int ah_load_save_file(
    const wchar_t* path_w,
    const int64_t* live_cat_ids, int live_cat_count,
    AHCatInfo* cats, int* cat_count,
    AHPedigreeData* ped, int* out_current_day, int* out_match_count) {
    *cat_count = 0;
    if (out_match_count) *out_match_count = 0;
    if (out_current_day) *out_current_day = 1;
    AHSqliteApi sql = {0};
    if (!ah_sqlite_init(&sql)) return 0;

    char utf8_path[MAX_PATH * 3];
    if (!WideCharToMultiByte(CP_UTF8, 0, path_w, -1, utf8_path, sizeof(utf8_path), NULL, NULL)) return 0;

    sqlite3* db = NULL;
    if (sql.open_v2(utf8_path, &db, 1 /* SQLITE_OPEN_READONLY */, NULL) != 0 || !db) {
        if (db) sql.close_v2(db);
        return 0;
    }
    sql.busy_timeout(db, 800);

    int current_day = 1;
    sqlite3_stmt* st = NULL;
    if (sql.prepare_v2(db, "SELECT data FROM properties WHERE key='current_day'", -1, &st, NULL) == 0) {
        if (sql.step(st) == 100 /* SQLITE_ROW */) {
            current_day = (int)sql.column_int64(st, 0);
        }
        sql.finalize(st);
    }
    if (out_current_day) *out_current_day = current_day;

    if (ped) {
        memset(ped, 0, sizeof(*ped));
        if (sql.prepare_v2(db, "SELECT data FROM files WHERE key='pedigree'", -1, &st, NULL) == 0) {
            if (sql.step(st) == 100) {
                const uint8_t* blob = (const uint8_t*)sql.column_blob(st, 0);
                int bytes = sql.column_bytes(st, 0);
                if (blob && bytes > 0) ah_parse_pedigree(blob, (size_t)bytes, ped);
            }
            sql.finalize(st);
        }
    }

    int64_t hs_keys[AH_MAX_CATS];
    char hs_rooms[AH_MAX_CATS][64];
    int hs_count = 0;
    if (sql.prepare_v2(db, "SELECT data FROM files WHERE key='house_state'", -1, &st, NULL) == 0) {
        if (sql.step(st) == 100) {
            const uint8_t* blob = (const uint8_t*)sql.column_blob(st, 0);
            int bytes = sql.column_bytes(st, 0);
            if (blob && bytes > 0) {
                ah_parse_house_state_rooms(blob, (size_t)bytes, hs_keys, hs_rooms, AH_MAX_CATS, &hs_count);
            }
        }
        sql.finalize(st);
    }

    int matches = 0;
    if (sql.prepare_v2(db, "SELECT key, data FROM cats", -1, &st, NULL) == 0) {
        while (sql.step(st) == 100 && *cat_count < AH_MAX_CATS) {
            int64_t ck = sql.column_int64(st, 0);
            const uint8_t* blob = (const uint8_t*)sql.column_blob(st, 1);
            int bytes = sql.column_bytes(st, 1);
            AHCatInfo info;
            if (!blob || bytes <= 0 || !ah_parse_cat_blob(ck, blob, (size_t)bytes, current_day, &info)) continue;
            if (ped) {
                const AHPedigreeEntry* pe = ah_find_ped_entry(ped, ck);
                if (pe) { info.parent_a = pe->parent_a; info.parent_b = pe->parent_b; }
            }
            for (int h = 0; h < hs_count; h++) {
                if (hs_keys[h] == ck) {
                    info.in_house = 1;
                    ah_str_copy(info.current_room, sizeof(info.current_room), hs_rooms[h]);
                    break;
                }
            }
            for (int l = 0; l < live_cat_count; l++) {
                if (live_cat_ids[l] == ck) { matches++; break; }
            }
            cats[(*cat_count)++] = info;
        }
        sql.finalize(st);
    }
    sql.close_v2(db);
    if (out_match_count) *out_match_count = matches;
    return *cat_count > 0;
}

typedef struct {
    wchar_t path[MAX_PATH];
    FILETIME mtime;
} AHSaveCandidate;

static inline void ah_scan_saves_rec(const wchar_t* dir, AHSaveCandidate* out, int* count, int max_count) {
    wchar_t pattern[MAX_PATH];
    if (_snwprintf(pattern, MAX_PATH, L"%ls\\*", dir) < 0) return;
    pattern[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        wchar_t full[MAX_PATH];
        if (_snwprintf(full, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) < 0) continue;
        full[MAX_PATH - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (_wcsicmp(fd.cFileName, L"backup") != 0 && _wcsicmp(fd.cFileName, L"backups") != 0) {
                ah_scan_saves_rec(full, out, count, max_count);
            }
        } else {
            size_t len = wcslen(fd.cFileName);
            if (len > 4 && _wcsicmp(fd.cFileName + len - 4, L".sav") == 0 && *count < max_count) {
                wcscpy(out[*count].path, full);
                out[*count].mtime = fd.ftLastWriteTime;
                (*count)++;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static inline int ah_find_and_load_active_save(
    const int64_t* live_cat_ids, int live_cat_count,
    AHCatInfo* cats, int* cat_count,
    AHPedigreeData* ped, int* out_current_day, wchar_t matched_path[MAX_PATH]) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (!n || n >= MAX_PATH - 32) return 0;
    wchar_t root[MAX_PATH];
    _snwprintf(root, MAX_PATH, L"%ls\\Glaiel Games\\Mewgenics", appdata);
    root[MAX_PATH - 1] = 0;

    AHSaveCandidate cands[64];
    int ccount = 0;
    ah_scan_saves_rec(root, cands, &ccount, 64);
    if (ccount == 0) return 0;

    /* Sort newest first */
    for (int i = 0; i < ccount - 1; i++) {
        for (int j = i + 1; j < ccount; j++) {
            if (CompareFileTime(&cands[j].mtime, &cands[i].mtime) > 0) {
                AHSaveCandidate tmp = cands[i];
                cands[i] = cands[j];
                cands[j] = tmp;
            }
        }
    }

    int best_idx = -1, best_matches = -1;
    for (int i = 0; i < ccount; i++) {
        AHCatInfo* tmp_cats = (AHCatInfo*)malloc(sizeof(AHCatInfo) * AH_MAX_CATS);
        if (!tmp_cats) break;
        int tmp_cnt = 0, matches = 0, day = 1;
        if (ah_load_save_file(cands[i].path, live_cat_ids, live_cat_count, tmp_cats, &tmp_cnt, NULL, &day, &matches)) {
            if (matches > best_matches) {
                best_matches = matches;
                best_idx = i;
            }
        }
        free(tmp_cats);
        if (live_cat_count > 0 && best_matches == live_cat_count) break;
    }
    if (best_idx < 0 || (live_cat_count > 0 && best_matches <= 0)) return 0;
    if (matched_path) wcscpy(matched_path, cands[best_idx].path);
    int matches = 0;
    return ah_load_save_file(cands[best_idx].path, live_cat_ids, live_cat_count, cats, cat_count, ped, out_current_day, &matches);
}

#endif
