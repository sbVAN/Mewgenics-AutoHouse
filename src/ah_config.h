#ifndef AH_CONFIG_H
#define AH_CONFIG_H

#include "ah_types.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline void ah_config_defaults(AHConfig* cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->strategy = AH_STRAT_EARLY_ALL7;
    cfg->rearrange_furniture = 1;
    cfg->rearrange_cats = 1;
    cfg->clean_poop_on_apply = 1;
    cfg->no_neg_mut_mode = 1;
    cfg->include_utilities = 0;
}

static inline void ah_ensure_dir_w(const wchar_t* path) {
    wchar_t buf[MAX_PATH];
    wcsncpy(buf, path, MAX_PATH - 1);
    buf[MAX_PATH - 1] = 0;
    for (wchar_t* p = buf; *p; p++) {
        if (*p == L'/' || *p == L'\\') {
            if (p == buf + 2 && buf[1] == L':') continue;
            wchar_t saved = *p;
            *p = 0;
            CreateDirectoryW(buf, NULL);
            *p = saved;
        }
    }
    CreateDirectoryW(buf, NULL);
}

static inline int ah_atomic_write_text(const wchar_t* path, const char* text) {
    wchar_t tmp[MAX_PATH];
    if (_snwprintf(tmp, MAX_PATH, L"%ls.tmp", path) < 0) return 0;
    tmp[MAX_PATH - 1] = 0;
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD len = (DWORD)strlen(text);
    DWORD written = 0;
    int ok = WriteFile(h, text, len, &written, NULL) && written == len;
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmp);
        return 0;
    }
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

static inline void ah_config_paths(const wchar_t* mod_root, wchar_t cfg_path[MAX_PATH], wchar_t prot_path[MAX_PATH]) {
    wchar_t dir[MAX_PATH];
    _snwprintf(dir, MAX_PATH, L"%ls\\config", mod_root);
    dir[MAX_PATH - 1] = 0;
    ah_ensure_dir_w(dir);
    _snwprintf(cfg_path, MAX_PATH, L"%ls\\config.txt", dir);
    cfg_path[MAX_PATH - 1] = 0;
    _snwprintf(prot_path, MAX_PATH, L"%ls\\protected_cats.txt", dir);
    prot_path[MAX_PATH - 1] = 0;
}

static inline int ah_read_entire_file(const wchar_t* path, char* buf, size_t cap) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD sz = GetFileSize(h, NULL);
    if (sz == INVALID_FILE_SIZE || sz >= cap) { CloseHandle(h); return 0; }
    DWORD got = 0;
    int ok = ReadFile(h, buf, sz, &got, NULL) && got == sz;
    CloseHandle(h);
    if (ok) buf[got] = 0;
    return ok;
}

static inline void ah_config_load(const wchar_t* mod_root, AHConfig* cfg) {
    ah_config_defaults(cfg);
    if (!mod_root || !mod_root[0]) return;
    wchar_t cfg_path[MAX_PATH], prot_path[MAX_PATH];
    ah_config_paths(mod_root, cfg_path, prot_path);
    char buf[32768];
    if (ah_read_entire_file(cfg_path, buf, sizeof(buf))) {
        char* line = buf;
        while (line && *line) {
            char* next = strchr(line, '\n');
            if (next) *next++ = 0;
            size_t len = strlen(line);
            while (len && (line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = 0;
            char* eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                const char* k = line;
                int v = atoi(eq + 1);
                if (!strcmp(k, "strategy") && v >= 0 && v < AH_STRAT_COUNT) cfg->strategy = v;
                else if (!strcmp(k, "rearrange_furniture")) cfg->rearrange_furniture = !!v;
                else if (!strcmp(k, "rearrange_cats")) cfg->rearrange_cats = !!v;
                else if (!strcmp(k, "clean_poop_on_apply")) cfg->clean_poop_on_apply = !!v;
                else if (!strcmp(k, "no_neg_mut_mode")) cfg->no_neg_mut_mode = !!v;
                else if (!strcmp(k, "include_utilities")) cfg->include_utilities = !!v;
            }
            line = next;
        }
    }
    if (ah_read_entire_file(prot_path, buf, sizeof(buf))) {
        char* line = buf;
        while (line && *line) {
            char* next = strchr(line, '\n');
            if (next) *next++ = 0;
            while (*line == ' ' || *line == '\t') line++;
            if (*line && *line != '#') {
                int64_t id = _strtoi64(line, NULL, 10);
                if (id > 0 && !ah_is_protected_id(cfg, id) && cfg->protected_count < AH_MAX_CATS) {
                    cfg->protected_ids[cfg->protected_count++] = id;
                }
            }
            line = next;
        }
    }
}

static inline int ah_config_save(const wchar_t* mod_root, const AHConfig* cfg) {
    if (!mod_root || !mod_root[0] || !cfg) return 0;
    wchar_t cfg_path[MAX_PATH], prot_path[MAX_PATH];
    ah_config_paths(mod_root, cfg_path, prot_path);
    char cbuf[1024];
    snprintf(cbuf, sizeof(cbuf),
        "strategy=%d\n"
        "rearrange_furniture=%d\n"
        "rearrange_cats=%d\n"
        "clean_poop_on_apply=%d\n"
        "no_neg_mut_mode=%d\n"
        "include_utilities=%d\n",
        cfg->strategy,
        cfg->rearrange_furniture ? 1 : 0,
        cfg->rearrange_cats ? 1 : 0,
        cfg->clean_poop_on_apply ? 1 : 0,
        cfg->no_neg_mut_mode ? 1 : 0,
        cfg->include_utilities ? 1 : 0);
    int ok1 = ah_atomic_write_text(cfg_path, cbuf);
    char pbuf[16384];
    size_t used = 0;
    used += (size_t)snprintf(pbuf + used, sizeof(pbuf) - used, "# AutoHouse manually protected cat IDs\n");
    for (int i = 0; i < cfg->protected_count && used + 32 < sizeof(pbuf); i++) {
        used += (size_t)snprintf(pbuf + used, sizeof(pbuf) - used, "%lld\n", (long long)cfg->protected_ids[i]);
    }
    int ok2 = ah_atomic_write_text(prot_path, pbuf);
    return ok1 && ok2;
}

static inline void ah_toggle_protected_id(AHConfig* cfg, int64_t cat_id) {
    if (!cfg || cat_id <= 0) return;
    for (int i = 0; i < cfg->protected_count; i++) {
        if (cfg->protected_ids[i] == cat_id) {
            cfg->protected_ids[i] = cfg->protected_ids[--cfg->protected_count];
            return;
        }
    }
    if (cfg->protected_count < AH_MAX_CATS) {
        cfg->protected_ids[cfg->protected_count++] = cat_id;
    }
}

#endif
