/* Печать этикетки на локальный принтер через GDI (без PDF и SumatraPDF). */
#pragma once

#include <windows.h>

#include "label.h"

/* Принтер по умолчанию. Возвращает 1 при успехе. */
int printer_default(wchar_t *out, int cch);

/* Локальные принтеры: names — плоский массив max_names*cch_each.
 * Возвращает количество. */
int printer_list(wchar_t *names, int max_names, int cch_each);

/* Печатает copies копий этикетки. 0 — успех, иначе -1 и текст в err. */
int printer_print(const wchar_t *printer, const LabelData *data, int copies,
                  wchar_t *err, int err_cch);
