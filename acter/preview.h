#pragma once

#include <windows.h>

#include "config.h"
#include "receipt.h"

/* Отрисовать чек в BMP (для проверки вёрстки без принтера). */
int preview_bmp(const wchar_t *path, const Receipt *r, const Config *cfg, int dpi);
