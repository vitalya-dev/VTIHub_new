#pragma once

#include <windows.h>

#include "config.h"
#include "receipt.h"

#define IDC_DATE 1202
#define IDC_NAME 1203
#define IDC_QTY 1204
#define IDC_PRICE 1205
#define IDC_ITEMS 1206
#define IDC_TOTAL 1207
#define IDC_STATUS 1208
#define IDC_HINT 1209
#define IDC_PRINT_BTN 1210
#define IDC_LABEL_BASE 1230 /* 1230.. */

#define WM_APP_PRINT_DONE (WM_APP + 1)

/* Вид статуса: влияет только на цвет текста. */
enum {
    STATUS_KIND_IDLE = 0,
    STATUS_KIND_PENDING = 1,
    STATUS_KIND_OK = 2,
    STATUS_KIND_ERROR = 3,
};

typedef struct {
    HINSTANCE inst;
    HWND hwnd;
    HWND h_date;
    HWND h_name;
    HWND h_qty;
    HWND h_price;
    HWND h_list;
    HWND h_total;
    HWND h_status;
    HWND h_hint;
    HWND h_btn;
    HFONT font_ui;
    HFONT font_ui_bold;
    HFONT font_mono;
    HFONT font_total;
    int dpi;
    Config cfg;
    wchar_t cfg_path[MAX_PATH];
    BOOL busy;
    int status_kind;
    ReceiptItem items[RECEIPT_MAX_ITEMS];
    int item_count;
    int editing_index; /* -1 — добавляем новую позицию */
} App;

extern App g_app;

void ui_init(HWND hwnd);
int ui_scale(int value);
int ui_client_width(void);
int ui_client_height(void);
void ui_set_status(const wchar_t *text, int kind);
void ui_set_busy(BOOL busy);
void ui_update_total(void);
int ui_handle_enter(void);
void ui_add_item(void);
void ui_edit_selected(void);
void ui_remove_selected(void);
int ui_get_items(ReceiptItem *out, int *count, long long *total);
