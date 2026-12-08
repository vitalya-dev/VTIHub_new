#include "config.h"

#include <wchar.h>

#include "util.h"

#define INI_SECTION L"printer"
#define INI_KEY L"name"
#define INI_HOTKEY_SECTION L"hotkey"
#define INI_HOTKEY_KEY L"combo"
#define DEFAULT_HOTKEY L"win+`"

void config_default_path(wchar_t *out, int cch) {
    wchar_t exe[MAX_PATH];
    wchar_t *slash;

    if (out == NULL || cch <= 0) {
        return;
    }
    out[0] = L'\0';
    if (GetModuleFileNameW(NULL, exe, MAX_PATH) == 0) {
        return;
    }
    slash = wcsrchr(exe, L'\\');
    if (slash == NULL) {
        return;
    }
    *(slash + 1) = L'\0';
    _snwprintf(out, (size_t)cch, L"%lslabeler.ini", exe);
    out[cch - 1] = L'\0';
}

void config_load(Config *cfg, const wchar_t *path) {
    if (cfg == NULL) {
        return;
    }
    cfg->printer[0] = L'\0';
    wstr_copy(cfg->hotkey, 64, DEFAULT_HOTKEY);
    if (path == NULL || path[0] == L'\0') {
        return;
    }
    GetPrivateProfileStringW(INI_SECTION, INI_KEY, L"", cfg->printer,
                             (DWORD)(sizeof(cfg->printer) / sizeof(cfg->printer[0])), path);
    GetPrivateProfileStringW(INI_HOTKEY_SECTION, INI_HOTKEY_KEY, DEFAULT_HOTKEY, cfg->hotkey,
                             (DWORD)(sizeof(cfg->hotkey) / sizeof(cfg->hotkey[0])), path);
}

void config_save(const Config *cfg, const wchar_t *path) {
    if (cfg == NULL || path == NULL || path[0] == L'\0') {
        return;
    }
    WritePrivateProfileStringW(INI_SECTION, INI_KEY, cfg->printer, path);
}
