#include "app.h"

#include <commctrl.h>
#include <wchar.h>

#include "util.h"

/* Все размеры ниже — в пикселях при 96 DPI; ui_scale() переводит их в
 * реальные пиксели монитора. */
#define CLIENT_W 460
#define CLIENT_H 512
#define MARGIN 16
#define FIELD_W (CLIENT_W - 2 * MARGIN)
#define ROW_H 30
#define LABEL_H 20
#define HINT_H 66
#define STATUS_H 26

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
    int margin;
    int field_w;

    g_app.hwnd = hwnd;
    ensure_dpi();
    g_app.dpi = g_ui_dpi;

    g_app.font_ui = make_ui_font(12, FW_NORMAL);
    g_app.font_ui_bold = make_ui_font(12, FW_SEMIBOLD);

    margin = ui_scale(MARGIN);
    field_w = ui_scale(FIELD_W);

    g_app.h_phone = create_edit(hwnd, IDC_PHONE, 0);
    g_app.h_client = create_edit(hwnd, IDC_CLIENT, 0);
    g_app.h_model = create_edit(hwnd, IDC_MODEL, 0);
    g_app.h_issue = create_edit(hwnd, IDC_ISSUE,
                                ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL);
    SetWindowSubclass(g_app.h_issue, issue_edit_proc, 0, 0);
    g_app.h_acc = create_edit(hwnd, IDC_ACC, 0);
    g_app.h_status = create_label(hwnd, L"Готово к печати", IDC_STATUS);
    g_app.h_hint = create_label(hwnd,
                                L"Enter — печать этикетки\n"
                                L"Tab / Shift+Tab — переход по полям\n"
                                L"Shift+Enter в «Неисправности» — перенос строки",
                                IDC_HINT);

    SendMessageW(g_app.h_issue, EM_SETLIMITTEXT, 512, 0);
    SendMessageW(g_app.h_model, EM_SETLIMITTEXT, 128, 0);
    SendMessageW(g_app.h_phone, EM_SETLIMITTEXT, 32, 0);
    SendMessageW(g_app.h_client, EM_SETLIMITTEXT, 128, 0);
    SendMessageW(g_app.h_acc, EM_SETLIMITTEXT, 128, 0);

    /* Раскладка сверху вниз. */
    y = ui_scale(14);
    MoveWindow(create_label(hwnd, L"Телефон клиента", IDC_LABEL_BASE + 1), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_phone, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Имя клиента", IDC_LABEL_BASE + 2), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_client, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Модель техники", IDC_LABEL_BASE + 3), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_model, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 8);
    MoveWindow(create_label(hwnd, L"Характер неисправности", IDC_LABEL_BASE + 4), margin, y,
               field_w, ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_issue, margin, y, field_w, ui_scale(84), TRUE);
    y += ui_scale(84 + 16);
    MoveWindow(create_label(hwnd, L"Комплектация", IDC_LABEL_BASE + 5), margin, y, field_w,
               ui_scale(LABEL_H), TRUE);
    y += ui_scale(LABEL_H + 6);
    MoveWindow(g_app.h_acc, margin, y, field_w, ui_scale(ROW_H), TRUE);
    y += ui_scale(ROW_H + 10);

    MoveWindow(g_app.h_hint, margin, y, field_w, ui_scale(HINT_H), TRUE);
    y += ui_scale(HINT_H + 6);

    MoveWindow(g_app.h_status, margin, y, field_w, ui_scale(STATUS_H), TRUE);

    for (HWND control = GetWindow(hwnd, GW_CHILD); control != NULL;
         control = GetWindow(control, GW_HWNDNEXT)) {
        apply_ui_font(control);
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
}
