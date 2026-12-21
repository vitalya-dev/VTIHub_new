#include "app.h"

#include <commctrl.h>
#include <wchar.h>

#include "receipt.h"
#include "util.h"

/* Все размеры ниже — в пикселях при 96 DPI; ui_scale() переводит их в
 * реальные пиксели монитора. */
#define CLIENT_W 580
#define CLIENT_H 500
#define MARGIN 16
#define FIELD_W (CLIENT_W - 2 * MARGIN)
#define ROW_H 30
#define LABEL_H 20
#define ITEMS_H 210

static int g_ui_dpi = 0;

static void ensure_dpi(void) {
    HDC screen;

    if (g_ui_dpi > 0) {
        return;
    }
    screen = GetDC(NULL);
    g_ui_dpi = screen != NULL ? GetDeviceCaps(screen, LOGPIXELSY) : 96;
    if (screen != NULL) {
        ReleaseDC(NULL, screen);
    }
    if (g_ui_dpi <= 0) {
        g_ui_dpi = 96;
    }
}

int ui_scale(int value) {
    ensure_dpi();
    return MulDiv(value, g_ui_dpi, 96);
}

int ui_client_width(void) {
    return ui_scale(CLIENT_W);
}

int ui_client_height(void) {
    return ui_scale(CLIENT_H);
}

static HWND create_static(HWND parent, const wchar_t *text, int id, DWORD style) {
    return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
                           parent, (HMENU)(INT_PTR)id, g_app.inst, NULL);
}

static HWND create_edit(HWND parent, int id, DWORD extra_style) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extra_style, 0,
                           0, 0, 0, parent, (HMENU)(INT_PTR)id, g_app.inst, NULL);
}

static HFONT make_ui_font(int points, int weight, const wchar_t *face) {
    LOGFONTW lf;

    ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = -MulDiv(points, g_ui_dpi, 72);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wstr_copy(lf.lfFaceName, LF_FACESIZE, face);
    return CreateFontIndirectW(&lf);
}

static void apply_font(HWND control, HFONT font) {
    SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
}

/* Многострочный EDIT с ES_WANTRETURN отвечает на WM_GETDLGCODE как
 * DLGC_WANTALLKEYS, поэтому Tab застревает. Переводим фокус сами. */
static LRESULT CALLBACK items_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                        UINT_PTR id, DWORD_PTR data) {
    (void)id;
    (void)data;

    if (msg == WM_KEYDOWN && wp == VK_TAB) {
        BOOL previous = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        HWND next = GetNextDlgTabItem(GetParent(hwnd), hwnd, previous);

        if (next != NULL) {
            SetFocus(next);
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void ui_init(HWND hwnd) {
    int y;
    int margin;
    int field_w;
    int row_gap;
    int label_h;

    g_app.hwnd = hwnd;
    ensure_dpi();
    g_app.dpi = g_ui_dpi;

    g_app.font_ui = make_ui_font(12, FW_NORMAL, L"Segoe UI");
    g_app.font_ui_bold = make_ui_font(12, FW_SEMIBOLD, L"Segoe UI");
    g_app.font_mono = make_ui_font(11, FW_NORMAL, L"Consolas");
    g_app.font_total = make_ui_font(14, FW_SEMIBOLD, L"Segoe UI");

    margin = ui_scale(MARGIN);
    field_w = ui_scale(FIELD_W);
    row_gap = ui_scale(ROW_H + 8);
    label_h = ui_scale(LABEL_H + 6);

    /* Дата */
    {
        y = ui_scale(14);
        MoveWindow(create_static(hwnd, L"Дата", IDC_LABEL_BASE, SS_LEFT), margin, y, field_w,
                   ui_scale(LABEL_H), TRUE);
        y += label_h;
        g_app.h_date = create_edit(hwnd, IDC_DATE, 0);
        MoveWindow(g_app.h_date, margin, y, field_w, ui_scale(ROW_H), TRUE);
        y += row_gap;
    }

    /* Позиции */
    MoveWindow(create_static(hwnd, L"Позиции: по строке «Название | Кол-во | Цена» или «Название - Цена»",
                             IDC_LABEL_BASE + 5, SS_LEFT),
               margin, y, field_w, ui_scale(LABEL_H), TRUE);
    y += label_h;
    g_app.h_items = create_edit(hwnd, IDC_ITEMS,
                                ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL);
    SetWindowSubclass(g_app.h_items, items_edit_proc, 0, 0);
    MoveWindow(g_app.h_items, margin, y, field_w, ui_scale(ITEMS_H), TRUE);
    y += ui_scale(ITEMS_H + 8);

    /* Итог */
    g_app.h_total = create_static(hwnd, L"ИТОГО: 0 руб.", IDC_TOTAL, SS_RIGHT | SS_CENTERIMAGE);
    MoveWindow(g_app.h_total, margin, y, field_w, ui_scale(28), TRUE);
    y += ui_scale(34);

    /* Кнопка */
    g_app.h_btn = CreateWindowExW(0, L"BUTTON", L"Печать  (Ctrl+Enter)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0,
                                  0, hwnd, (HMENU)(INT_PTR)IDC_PRINT_BTN, g_app.inst, NULL);
    MoveWindow(g_app.h_btn, margin, y, ui_scale(220), ui_scale(34), TRUE);
    y += ui_scale(34 + 8);

    /* Подсказки и статус */
    g_app.h_hint = create_static(hwnd,
                                 L"Enter в позициях — новая строка, Ctrl+Enter или F5 — печать.\n"
                                 L"Tab / Shift+Tab — переход по полям.",
                                 IDC_HINT, SS_LEFT);
    MoveWindow(g_app.h_hint, margin, y, field_w, ui_scale(44), TRUE);
    y += ui_scale(44 + 4);

    g_app.h_status = create_static(hwnd, L"Готово", IDC_STATUS, SS_LEFT);
    MoveWindow(g_app.h_status, margin, y, field_w, ui_scale(24), TRUE);

    SendMessageW(g_app.h_date, EM_SETLIMITTEXT, 63, 0);
    SendMessageW(g_app.h_items, EM_SETLIMITTEXT, 8000, 0);

    for (HWND control = GetWindow(hwnd, GW_CHILD); control != NULL;
         control = GetWindow(control, GW_HWNDNEXT)) {
        if (control == g_app.h_items) {
            apply_font(control, g_app.font_mono);
        } else if (control == g_app.h_total) {
            apply_font(control, g_app.font_total);
        } else if (control == g_app.h_btn) {
            apply_font(control, g_app.font_ui_bold);
        } else {
            apply_font(control, g_app.font_ui);
        }
    }

    ui_update_total();
}

void ui_set_status(const wchar_t *text, int kind) {
    g_app.status_kind = kind;
    SetWindowTextW(g_app.h_status, text);
    InvalidateRect(g_app.h_status, NULL, TRUE);
    UpdateWindow(g_app.h_status);
}

void ui_set_busy(BOOL busy) {
    g_app.busy = busy;
    EnableWindow(g_app.h_btn, !busy);
}

void ui_update_total(void) {
    wchar_t text[8192];
    ReceiptItem items[RECEIPT_MAX_ITEMS];
    int count = 0;
    long long total = 0;
    wchar_t err[256];
    wchar_t line[128];

    if (g_app.h_items == NULL || g_app.h_total == NULL) {
        return;
    }
    GetWindowTextW(g_app.h_items, text, (int)(sizeof(text) / sizeof(text[0])));
    wstr_strip_cr(text);
    wstr_trim(text);
    if (text[0] == L'\0') {
        SetWindowTextW(g_app.h_total, L"ИТОГО: 0 руб.");
        return;
    }
    if (receipt_parse_items(text, items, RECEIPT_MAX_ITEMS, &count, &total, err,
                            (int)(sizeof(err) / sizeof(err[0])))) {
        wchar_t money[64];

        format_money(total, money, (int)(sizeof(money) / sizeof(money[0])));
        _snwprintf(line, 128, L"ИТОГО: %ls руб.", money);
        line[127] = L'\0';
        SetWindowTextW(g_app.h_total, line);
    } else {
        SetWindowTextW(g_app.h_total, L"ИТОГО: —");
    }
}
