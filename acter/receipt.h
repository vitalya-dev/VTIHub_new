/* Акт выполненных работ в виде чека: разбор позиций и отрисовка. */
#pragma once

#include <windows.h>

#include "config.h"

#define RECEIPT_MAX_ITEMS 64

typedef struct {
    wchar_t name[192];
    int qty;
    long long price_kop;
} ReceiptItem;

typedef struct {
    wchar_t date[64];
    ReceiptItem items[RECEIPT_MAX_ITEMS];
    int item_count;
    long long total_kop;
} Receipt;

/* Разобрать список позиций: по строке на позицию.
 * Форматы: «Название | Кол-во | Цена», «Название | Цена», «Название - Цена».
 * Возвращает 1 при успехе, 0 — ошибка в err. */
int receipt_parse_items(const wchar_t *text, ReceiptItem *items, int max_items,
                        int *out_count, long long *out_total, wchar_t *err, int err_cch);

/* 845000 -> "8 450", 845050 -> "8 450.50". */
void format_money(long long kop, wchar_t *out, int cch);

/* Отрисовать чек (draw=TRUE) или только измерить высоту (draw=FALSE).
 * Возвращает высоту чека в пикселях при данном dpi. */
int receipt_layout(HDC dc, const Receipt *r, const Config *cfg, int dpi, int width, BOOL draw);

int receipt_load_fonts(HINSTANCE inst);
