/* TSPL/TSPL2-задание для прямой (RAW) печати этикетки без драйвера. */
#pragma once

#include <windows.h>

#include "label.h"

/* Рисует этикетку в 1-битную картинку и пишет TSPL-задание в файл.
 * copies — число копий (PRINT copies,1). Возвращает 0 при успехе, -1 при ошибке. */
int tspl_write(const wchar_t *path, const LabelData *data, int dpi, int copies);
