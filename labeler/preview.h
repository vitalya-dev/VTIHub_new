/* Превью этикетки в BMP без принтера — для проверки вёрстки. */
#pragma once

#include <windows.h>

#include "label.h"

/* Рендерит этикетку в 24-битный BMP. 0 — успех. */
int preview_bmp(const wchar_t *path, const LabelData *data, int dpi);
