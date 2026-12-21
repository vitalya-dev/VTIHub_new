/* Настройки в acter.ini рядом с exe. */
#pragma once

#include <windows.h>

typedef struct {
    wchar_t printer[256];
    wchar_t hotkey[64];
    wchar_t company[256];
    wchar_t address[256];
    wchar_t phone[128];
    wchar_t footer[256];
} Config;

/* %EXE_DIR%\acter.ini */
void config_default_path(wchar_t *out, int cch);

void config_load(Config *cfg, const wchar_t *path);
void config_save(const Config *cfg, const wchar_t *path);
