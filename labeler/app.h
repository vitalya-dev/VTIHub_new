#pragma once

#include <windows.h>

#include "config.h"

#define IDC_PRINTER 1001
#define IDC_PHONE 1002
#define IDC_MODEL 1003
#define IDC_ISSUE 1004
#define IDC_ACC 1005
#define IDC_STATUS 1006
#define IDC_ACC_BASE 1010 /* 1010..1013 */
#define IDC_PRINT_BASE 1020 /* 1020..1022 */
#define IDC_LABEL_BASE 1030 /* 1030.. */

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
    HWND h_printer;
    HWND h_phone;
    HWND h_model;
    HWND h_issue;
    HWND h_acc;
    HWND h_status;
    HWND h_acc_btn[4];
    HWND h_print_btn[3];
    HFONT font_ui;
    HFONT font_ui_bold;
    HFONT font_ui_big;
    int dpi;
    Config cfg;
    wchar_t cfg_path[MAX_PATH];
    BOOL busy;
    int status_kind;
} App;

extern App g_app;

void ui_init(HWND hwnd);
int ui_scale(int value);
int ui_client_width(void);
int ui_client_height(void);
void ui_fill_printers(void);
void ui_apply_saved_printer(void);
void ui_set_status(const wchar_t *text, int kind);
void ui_set_busy(BOOL busy);
void ui_save_printer_choice(void);
int ui_current_printer(wchar_t *out, int cch);
