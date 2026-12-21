#pragma once

#include <windows.h>

#include "config.h"
#include "receipt.h"

int printer_default(wchar_t *out, int cch);
int printer_list(wchar_t *names, int max_names, int cch_each);

/* Напечатать акт-чек на принтер (GDI, своя длина страницы под содержимое).
 * Возвращает 0 при успехе, -1 — ошибка в err. */
int printer_print_receipt(const wchar_t *printer, const Receipt *r, const Config *cfg,
                          wchar_t *err, int err_cch);
