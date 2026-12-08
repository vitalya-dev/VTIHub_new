#include "app.h"

#include <commctrl.h>
#include <wchar.h>

#include "printer.h"
#include "util.h"

/* Все размеры ниже — в пикселях при 96 DPI; ui_scale() переводит их в
 * реальные пиксели монитора. */
#define CLIENT_W 460
#define CLIENT_H 550
#define MARGIN 16
#define FIELD_W (CLIENT_W - 2 * MARGIN)
#define ROW_H 30
#define LABEL_H 20
#define BUTTON_H 56
#define ACC_BUTTON_H 30
#define STATUS_H 26

#define MAX_PRINTERS 64
#define PRINTER_NAME_MAX 256

static const wchar_t *ACC_NAMES[4] = {L"БП", L"Сумка", L"Кабель", L"Мышь"};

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

static HWND create_label(HWND parent, const wchar_t *text, int id) {
    return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0,
                           parent, (HMENU)(INT_PTR)id, g_app.inst, NULL);
}

static HWND create_edit(HWND parent, int id, DWORD extra_style) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extra_style, 0,
                           0, 0, 0, parent, (HMENU)(INT_PTR)id, g_app.inst, NULL);
}

static HWND create_button(HWND parent, const wchar_t *text, int id) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                           0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_app.inst, NULL);
}

static HFONT make_ui_font(int points, int weight) {
    LOGFONTW lf;

    ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = -MulDiv(points, g_ui_dpi, 72);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wstr_copy(lf.lfFaceName, LF_FACESIZE, L"Segoe UI");
    return CreateFontIndirectW(&lf);
}

static void apply_ui_font(HWND control) {
    SendMessageW(control, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
}

/* Многострочный EDIT с ES_WANTRETURN отвечает на WM_GETDLGCODE как
 * DLGC_WANTALLKEYS, поэтому IsDialogMessage отдаёт ему Tab и фокус застревает.
 * Переводим фокус сами: Tab — вперёд, Shift+Tab — назад. */
static LRESULT CALLBACK issue_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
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
    int i;
    int margin;
    int field_w;

    g_app.hwnd = hwnd;
    ensure_dpi();
    g_app.dpi = g_ui_dpi;

    g_app.font_ui = make_ui_font(12, FW_NORMAL);
    g_app.font_ui_bold = make_ui_font(12, FW_SEMIBOLD);
    g_app.font_ui_big = make_ui_font(14, FW_SEMIBOLD);

    margin = ui_scale(MARGIN);
    field_w = ui_scale(FIELD_W);

    g_app.h_printer = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                                          CBS_DROPDOWNLIST,
                                      0, 0, 0, 240, hwnd, (HMENU)(INT_PTR)IDC_PRINTER, g_app.inst,
                                      NULL);
    g_app.h_phone = create_edit(hwnd, IDC_PHONE, 0);
    g_app.h_model = create_edit(hwnd, IDC_MODEL, 0);
    g_app.h_issue = create_edit(hwnd, IDC_ISSUE,
                                ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL);
    SetWindowSubclass(g_app.h_issue, issue_edit_proc, 0, 0);
    g_app.h_acc = create_edit(hwnd, IDC_ACC, 0);
    g_app.h_status = create_label(hwnd, L"Готово к печати", IDC_STATUS);

    for (i = 0; i < 4; i++) {
        wchar_t text[32];

        _snwprintf(text, 32, L"+%ls", ACC_NAMES[i]);
        text[31] = L'\0';
        g_app.h_acc_btn[i] = create_button(hwnd, text, IDC_ACC_BASE + i);
    }
    for (i = 0; i < 3; i++) {
        wchar_t text[32];

        _snwprintf(text, 32, L"Печать x%d", i + 1);
        text[31] = L'\0';
        g_app.h_print_btn[i] = create_button(hwnd, text, IDC_PRINT_BASE + i);
    }

    SendMessageW(g_app.h_issue, EM_SETLIMITTEXT, 512, 0);
    SendMessageW(g_app.h_model, EM_SETLIMITTEXT, 128, 0);
    SendMessageW(g_app.h_phone, EM_SETLIMITTEXT, 32, 0);
    SendMessageW(g_app.h_acc, EM_SETLIMITTEXT, 128, 0);

    /* Раскладка сверху вниз. */
    y = ui_scale(14);
    MoveWindow(create_label(hwnd, L"Принтер", IDC_LABEL_BASE + 0), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_printer, margin, y, field_w, ui_scale(240), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Телефон клиента", IDC_LABEL_BASE + 1), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_phone, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Модель техники", IDC_LABEL_BASE + 2), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_model, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Характер неисправности", IDC_LABEL_BASE + 3), margin, y,
               field_w, ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_issue, margin, y, field_w, ui_scale(84), TRUE);
    y += ui_scale(84 + 16);
    MoveWindow(create_label(hwnd, L"Комплектация", IDC_LABEL_BASE + 4), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_acc, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);

    {
        int gap = ui_scale(6);
        int width = (field_w - gap * 3) / 4;

        for (i = 0; i < 4; i++) {
            MoveWindow(g_app.h_acc_btn[i], margin + i * (width + gap), y, width,
                       ui_scale(ACC_BUTTON_H), TRUE);
        }
        y += ui_scale(ACC_BUTTON_H + 12);
    }

    {
        int gap = ui_scale(10);
        int width = (field_w - gap * 2) / 3;

        for (i = 0; i < 3; i++) {
            MoveWindow(g_app.h_print_btn[i], margin + i * (width + gap), y, width,
                       ui_scale(BUTTON_H), TRUE);
        }
        y += ui_scale(BUTTON_H + 12);
    }

    MoveWindow(g_app.h_status, margin, y, field_w, ui_scale(STATUS_H), TRUE);

    for (HWND control = GetWindow(hwnd, GW_CHILD); control != NULL;
         control = GetWindow(control, GW_HWNDNEXT)) {
        apply_ui_font(control);
    }
    SendMessageW(g_app.h_printer, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    for (i = 0; i < 3; i++) {
        SendMessageW(g_app.h_print_btn[i], WM_SETFONT, (WPARAM)g_app.font_ui_big, TRUE);
    }

    SetFocus(g_app.h_phone);
}

void ui_set_status(const wchar_t *text, int kind) {
    g_app.status_kind = kind;
    SetWindowTextW(g_app.h_status, text);
    InvalidateRect(g_app.h_status, NULL, TRUE);
    UpdateWindow(g_app.h_status);
}

void ui_set_busy(BOOL busy) {
    g_app.busy = busy;
    for (int i = 0; i < 3; i++) {
        EnableWindow(g_app.h_print_btn[i], !busy);
    }
    EnableWindow(g_app.h_printer, !busy);
}

void ui_fill_printers(void) {
    wchar_t names[MAX_PRINTERS * PRINTER_NAME_MAX];
    int count;

    count = printer_list(names, MAX_PRINTERS, PRINTER_NAME_MAX);
    SendMessageW(g_app.h_printer, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < count; i++) {
        SendMessageW(g_app.h_printer, CB_ADDSTRING, 0,
                     (LPARAM)(names + (size_t)i * PRINTER_NAME_MAX));
    }
}

static int combo_select_text(const wchar_t *text) {
    LRESULT index;

    if (text == NULL || text[0] == L'\0') {
        return -1;
    }
    index = SendMessageW(g_app.h_printer, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)text);
    if (index != CB_ERR) {
        SendMessageW(g_app.h_printer, CB_SETCURSEL, (WPARAM)index, 0);
        return (int)index;
    }
    return -1;
}

void ui_apply_saved_printer(void) {
    wchar_t default_printer[PRINTER_NAME_MAX];
    LRESULT count = SendMessageW(g_app.h_printer, CB_GETCOUNT, 0, 0);

    if (count == CB_ERR || count == 0) {
        return;
    }
    if (combo_select_text(g_app.cfg.printer) >= 0) {
        return;
    }
    if (printer_default(default_printer, PRINTER_NAME_MAX) &&
        combo_select_text(default_printer) >= 0) {
        return;
    }
    SendMessageW(g_app.h_printer, CB_SETCURSEL, 0, 0);
}

int ui_current_printer(wchar_t *out, int cch) {
    LRESULT index;
    LRESULT length;

    if (out == NULL || cch <= 0) {
        return 0;
    }
    out[0] = L'\0';
    index = SendMessageW(g_app.h_printer, CB_GETCURSEL, 0, 0);
    if (index == CB_ERR) {
        return 0;
    }
    length = SendMessageW(g_app.h_printer, CB_GETLBTEXTLEN, (WPARAM)index, 0);
    if (length == CB_ERR || length <= 0) {
        return 0;
    }
    SendMessageW(g_app.h_printer, CB_GETLBTEXT, (WPARAM)index, (LPARAM)out);
    out[cch - 1] = L'\0';
    return 1;
}

void ui_save_printer_choice(void) {
    if (ui_current_printer(g_app.cfg.printer, 256)) {
        config_save(&g_app.cfg, g_app.cfg_path);
    }
}
