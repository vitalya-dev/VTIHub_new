#include "config.h"

#include <wchar.h>

#include "util.h"

#define INI_SECTION L"printer"
#define INI_KEY L"name"
#define INI_HOTKEY_SECTION L"hotkey"
#define INI_HOTKEY_KEY L"combo"
#define INI_RECEIPT_SECTION L"receipt"
#define DEFAULT_HOTKEY L"ctrl+alt+a"
#define DEFAULT_COMPANY L"ООО «ВТИ»"
#define DEFAULT_ADDRESS L"ул. Советская 26, г. Керчь"
#define DEFAULT_PHONE L"8 (978) 762-89-67"
#define DEFAULT_FOOTER L"Спасибо за обращение!"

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
    _snwprintf(out, (size_t)cch, L"%lsacter.ini", exe);
    out[cch - 1] = L'\0';
}

static void read_value(const wchar_t *path, const wchar_t *section, const wchar_t *key,
                       const wchar_t *fallback, wchar_t *out, int cch) {
    GetPrivateProfileStringW(section, key, fallback, out, (DWORD)cch, path);
    out[cch - 1] = L'\0';
}

void config_load(Config *cfg, const wchar_t *path) {
    if (cfg == NULL) {
        return;
    }
    ZeroMemory(cfg, sizeof(*cfg));
    wstr_copy(cfg->hotkey, 64, DEFAULT_HOTKEY);
    wstr_copy(cfg->company, 256, DEFAULT_COMPANY);
    wstr_copy(cfg->address, 256, DEFAULT_ADDRESS);
    wstr_copy(cfg->phone, 128, DEFAULT_PHONE);
    wstr_copy(cfg->footer, 256, DEFAULT_FOOTER);
    if (path == NULL || path[0] == L'\0') {
        return;
    }
    read_value(path, INI_SECTION, INI_KEY, L"", cfg->printer, 256);
    read_value(path, INI_HOTKEY_SECTION, INI_HOTKEY_KEY, DEFAULT_HOTKEY, cfg->hotkey, 64);
    read_value(path, INI_RECEIPT_SECTION, L"company", DEFAULT_COMPANY, cfg->company, 256);
    read_value(path, INI_RECEIPT_SECTION, L"address", DEFAULT_ADDRESS, cfg->address, 256);
    read_value(path, INI_RECEIPT_SECTION, L"phone", DEFAULT_PHONE, cfg->phone, 128);
    read_value(path, INI_RECEIPT_SECTION, L"footer", DEFAULT_FOOTER, cfg->footer, 256);
}

void config_save(const Config *cfg, const wchar_t *path) {
    if (cfg == NULL || path == NULL || path[0] == L'\0') {
        return;
    }
    WritePrivateProfileStringW(INI_SECTION, INI_KEY, cfg->printer, path);
}
