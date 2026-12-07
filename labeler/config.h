/* Настройки в labeler.ini рядом с exe. */
#pragma once

#include <windows.h>

typedef struct {
    wchar_t printer[256];
    wchar_t hotkey[64];
} Config;

/* %EXE_DIR%\labeler.ini */
void config_default_path(wchar_t *out, int cch);

void config_load(Config *cfg, const wchar_t *path);
void config_save(const Config *cfg, const wchar_t *path);
