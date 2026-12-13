#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../build/exe_guard.h"
#include "../build/asset_guard.h"
#include "ah_ui.h"

static int ah_file_sha256_matches(const wchar_t* path, const unsigned char expected[32]) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    unsigned char buf[65536], actual[32];
    DWORD read = 0;
    int ok = 0;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0 &&
        BCryptCreateHash(alg, &hash, NULL, 0, NULL, 0, 0) >= 0) {
        while (ReadFile(file, buf, sizeof(buf), &read, NULL) && read > 0) {
            if (BCryptHashData(hash, buf, read, 0) < 0) goto cleanup;
        }
        if (GetLastError() == ERROR_SUCCESS || read == 0) {
            if (BCryptFinishHash(hash, actual, sizeof(actual), 0) >= 0) {
                ok = memcmp(actual, expected, 32) == 0;
            }
        }
    }
cleanup:
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

static int ah_canonical_path(const wchar_t* in, wchar_t* out) {
    DWORD n = GetFullPathNameW(in, MAX_PATH, out, NULL);
    if (!n || n >= MAX_PATH) return 0;
    for (DWORD i = 0; i < n; i++) if (out[i] == L'/') out[i] = L'\\';
    while (n > 3 && out[n - 1] == L'\\') out[--n] = 0;
    return 1;
}

static const char* ah_check_assets_and_root(void) {
    wchar_t dll_path[MAX_PATH], parent[MAX_PATH], sibling[MAX_PATH], actual[MAX_PATH];
    DWORD len = GetModuleFileNameW(ah_own_module, dll_path, MAX_PATH);
    if (!len || len >= MAX_PATH || !ah_canonical_path(dll_path, parent)) return "invalid_dll_path";
    wchar_t* slash = wcsrchr(parent, L'\\');
    if (!slash) return "invalid_parent_path";
    if (slash == parent + 2) slash[1] = 0;
    else *slash = 0;
    if (wcslen(parent) + 16 >= MAX_PATH) return "path_too_long";
    wcscpy(sibling, parent);
    wcscat(sibling, L"\\AutoHouse");
    if (!ah_canonical_path(sibling, actual)) return "invalid_sibling_path";
    wcscpy(sibling, actual);

    int argc = 0, enabled = 0, paths = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return "cmdline_parse_failed";
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"-modpaths")) { paths = 1; continue; }
        if (argv[i][0] == L'-') { paths = 0; continue; }
        if (paths && argv[i][0] && ah_canonical_path(argv[i], actual)) {
            if (!_wcsicmp(parent, actual)) enabled |= 1;
            if (!_wcsicmp(sibling, actual)) enabled |= 2;
        }
    }
    LocalFree(argv);
    if (enabled == 0) return "disabled_in_modpaths";
    if (enabled == 3) return "ambiguous_modpaths";
    const wchar_t* root = (enabled == 1) ? parent : sibling;
    wcsncpy(ah_mod_root, root, MAX_PATH - 1);
    ah_mod_root[MAX_PATH - 1] = 0;

    if (wcslen(root) + 40 >= MAX_PATH) return "root_path_too_long";
    wcscpy(actual, root); wcscat(actual, L"\\swfs\\auto_house.swf");
    if (GetFileAttributesW(actual) == INVALID_FILE_ATTRIBUTES) return "swf_missing";
    if (!ah_file_sha256_matches(actual, EXPECTED_SWF_SHA256)) return "swf_hash_mismatch";
    wcscpy(actual, root); wcscat(actual, L"\\swfs\\swflist.gon.append");
    if (GetFileAttributesW(actual) == INVALID_FILE_ATTRIBUTES) return "append_missing";
    if (!ah_file_sha256_matches(actual, EXPECTED_APPEND_SHA256)) return "append_hash_mismatch";
    return NULL;
}

static int ah_check_exe_hash(void) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    return n > 0 && n < MAX_PATH && ah_file_sha256_matches(path, EXPECTED_SHA256);
}

static void ah_update_entry(void* ui) {
    ah_orig_update(ui);
    if (InterlockedCompareExchange(&ah_initialized, 1, 0) == 0) {
        int exe_ok = ah_check_exe_hash();
        const char* ast_err = ah_check_assets_and_root();
        if (exe_ok && !ast_err) {
            ah_initialized = 2;
            ah_ui_enabled =
                ah_install_hook(AH_RVA_INPUT, 0, (void*)ah_ui_input, (void**)&ah_orig_input, 60, "AutoHouse.Input") &&
                ah_install_hook(AH_RVA_HIT,   0, (void*)ah_ui_hit,   (void**)&ah_orig_hit,   60, "AutoHouse.Hit") &&
                ah_install_hook(AH_RVA_HOVER, 0, (void*)ah_ui_hover, (void**)&ah_orig_hover, 60, "AutoHouse.Hover");
            ah_config_load(ah_mod_root, &ah_cfg);
            ah_log_msg(ah_ui_enabled ? "AutoHouse initialized cleanly (coexisting mode)." : "AutoHouse failed to install input hooks.");
        } else {
            ah_initialized = 3;
            char msg[180];
            if (!exe_ok) snprintf(msg, sizeof(msg), "Inactive: unsupported Mewgenics.exe build.");
            else snprintf(msg, sizeof(msg), "Inactive: asset check failed (%s).", ast_err);
            ah_log_msg(msg);
        }
    }
    ah_ui_update(ui);
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    ah_own_module = module;
    DisableThreadLibraryCalls(module);
    ah_base = (ah_byte*)GetModuleHandleW(NULL);
    HMODULE loader = GetModuleHandleW(L"version.dll");
    if (!loader) return TRUE;
    ah_install_hook = (AHInstallFn)(void*)GetProcAddress(loader, "MJ_InstallHook");
    int (*mj_ver)(void) = (int (*)(void))(void*)GetProcAddress(loader, "MJ_GetVersion");
    ah_log = (AHLogFn)(void*)GetProcAddress(loader, "MJ_Log");
    if (!ah_install_hook || !mj_ver || mj_ver() < 3) return TRUE;

    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)ah_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return TRUE;
    IMAGE_NT_HEADERS64* pe = (IMAGE_NT_HEADERS64*)(ah_base + dos->e_lfanew);
    const char* gate_fail = NULL;
    if (pe->Signature != IMAGE_NT_SIGNATURE ||
        pe->FileHeader.TimeDateStamp != 0x6a9c51e5 ||
        pe->OptionalHeader.SizeOfImage != 0x1574000) {
        gate_fail = "pe_mismatch";
    } else if (memcmp(ah_base + AH_RVA_UPDATE + 24, UPDATE_BYTES + 24, sizeof(UPDATE_BYTES) - 24) != 0) {
        gate_fail = "update_tail";
    } else if (memcmp(ah_base + AH_RVA_INPUT + 24, INPUT_BYTES + 24, sizeof(INPUT_BYTES) - 24) != 0) {
        gate_fail = "input_tail";
    } else if (memcmp(ah_base + AH_RVA_HIT + 24, HIT_BYTES + 24, sizeof(HIT_BYTES) - 24) != 0) {
        gate_fail = "hit_tail";
    } else if (memcmp(ah_base + AH_RVA_HOVER + 24, HOVER_BYTES + 24, sizeof(HOVER_BYTES) - 24) != 0) {
        gate_fail = "hover_tail";
    } else if (memcmp(ah_base + AH_RVA_HOUSE_MOVE, HOUSE_MOVE_BYTES, sizeof(HOUSE_MOVE_BYTES)) != 0) {
        gate_fail = "house_move";
    } else if (memcmp(ah_base + AH_RVA_POP_POOP, POP_POOP_BYTES, sizeof(POP_POOP_BYTES)) != 0) {
        gate_fail = "pop_poop";
    } else if (memcmp(ah_base + AH_RVA_RESOLVE_CAT, RESOLVE_CAT_BYTES, sizeof(RESOLVE_CAT_BYTES)) != 0) {
        gate_fail = "resolve_cat";
    } else if (memcmp(ah_base + AH_RVA_DONATE_CAT, DONATE_CAT_BYTES, sizeof(DONATE_CAT_BYTES)) != 0) {
        gate_fail = "donate_cat";
    } else if (memcmp(ah_base + AH_RVA_REMOVE_CAT, REMOVE_CAT_BYTES, sizeof(REMOVE_CAT_BYTES)) != 0) {
        gate_fail = "remove_cat";
    }
    if (gate_fail) {
        if (ah_log) ah_log("AutoHouse", "Signature gate failed (%s); mod stayed inactive.", gate_fail);
        return TRUE;
    }

    ah_install_hook(AH_RVA_UPDATE, 0, (void*)ah_update_entry, (void**)&ah_orig_update, 60, "AutoHouse.Update");
    return TRUE;
}
