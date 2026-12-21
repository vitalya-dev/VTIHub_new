#include "app.h"

#include <commctrl.h>
#include <wchar.h>

#include "receipt.h"
#include "util.h"

/* Все размеры ниже — в пикселях при 96 DPI; ui_scale() переводит их в
 * реальные пиксели монитора. */
#define CLIENT_W 580
#define CLIENT_H 536
#define MARGIN 16
#define FIELD_W (CLIENT_W - 2 * MARGIN)
#define ROW_H 30
#define LABEL_H 20
#define LIST_H 230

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

static void focus_select(HWND control) {
    SetFocus(control);
    SendMessageW(control, EM_SETSEL, 0, -1);
}

static void get_field_text(HWND control, wchar_t *buf, int cch) {
    if (cch <= 0) {
        return;
    }
    GetWindowTextW(control, buf, cch);
    buf[cch - 1] = L'\0';
    wstr_strip_cr(buf);
    wstr_trim(buf);
}

static void reset_fields(void) {
    SetWindowTextW(g_app.h_name, L"");
    SetWindowTextW(g_app.h_qty, L"1");
    SetWindowTextW(g_app.h_price, L"");
    g_app.editing_index = -1;
}

static void cancel_edit(void) {
    if (g_app.editing_index < 0) {
        return;
    }
    reset_fields();
    ui_set_status(L"Редактирование отменено", STATUS_KIND_IDLE);
    focus_select(g_app.h_name);
}

static void set_list_font(void) {
    if (g_app.h_list != NULL) {
        apply_font(g_app.h_list, g_app.font_ui);
    }
}

static void refresh_list(void) {
    LVITEMW item;

    if (g_app.h_list == NULL) {
        return;
    }
    ListView_DeleteAllItems(g_app.h_list);
    for (int i = 0; i < g_app.item_count; i++) {
        const ReceiptItem *it = &g_app.items[i];
        wchar_t qty[16];
        wchar_t price[64];
        wchar_t sum[64];

        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.iSubItem = 0;
        item.pszText = (LPWSTR)it->name;
        ListView_InsertItem(g_app.h_list, &item);

        _snwprintf(qty, 16, L"%d", it->qty);
        qty[15] = L'\0';
        format_money(it->price_kop, price, 64);
        format_money(it->price_kop * it->qty, sum, 64);
        ListView_SetItemText(g_app.h_list, i, 1, qty);
        ListView_SetItemText(g_app.h_list, i, 2, price);
        ListView_SetItemText(g_app.h_list, i, 3, sum);
    }
    ui_update_total();
}

/* Поля ввода: выделяем содержимое при фокусе, Esc отменяет редактирование. */
static LRESULT CALLBACK field_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                        UINT_PTR id, DWORD_PTR data) {
    (void)id;
    (void)data;

    if (msg == WM_SETFOCUS) {
        LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);

        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        return result;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        cancel_edit();
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

/* Список позиций: F2/Enter — изменить, Delete — удалить. */
static LRESULT CALLBACK list_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                  DWORD_PTR data) {
    (void)id;
    (void)data;

    if (msg == WM_KEYDOWN) {
        if (wp == VK_DELETE) {
            ui_remove_selected();
            return 0;
        }
        if (wp == VK_F2) {
            ui_edit_selected();
            return 0;
        }
    }
    if (msg == WM_LBUTTONDBLCLK) {
        LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);

        ui_edit_selected();
        return result;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void init_columns(void) {
    struct {
        const wchar_t *title;
        int width;
        int fmt;
    } cols[4] = {
        {L"Позиция", 248, LVCFMT_LEFT},
        {L"Кол-во", 76, LVCFMT_RIGHT},
        {L"Цена", 100, LVCFMT_RIGHT},
        {L"Сумма", 116, LVCFMT_RIGHT},
    };

    for (int i = 0; i < 4; i++) {
        LVCOLUMNW col;

        ZeroMemory(&col, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
        col.fmt = cols[i].fmt;
        col.cx = ui_scale(cols[i].width);
        col.pszText = (LPWSTR)cols[i].title;
        col.iSubItem = i;
        ListView_InsertColumn(g_app.h_list, i, &col);
    }
}

void ui_init(HWND hwnd) {
    int y;
    int margin;
    int field_w;
    int label_h;
    INITCOMMONCONTROLSEX icc;

    g_app.hwnd = hwnd;
    ensure_dpi();
    g_app.dpi = g_ui_dpi;
    g_app.editing_index = -1;
    g_app.item_count = 0;

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g_app.font_ui = make_ui_font(12, FW_NORMAL, L"Segoe UI");
    g_app.font_ui_bold = make_ui_font(12, FW_SEMIBOLD, L"Segoe UI");
    g_app.font_mono = make_ui_font(11, FW_NORMAL, L"Consolas");
    g_app.font_total = make_ui_font(14, FW_SEMIBOLD, L"Segoe UI");

    margin = ui_scale(MARGIN);
    field_w = ui_scale(FIELD_W);
    label_h = ui_scale(LABEL_H + 6);

    /* Дата — просто метка, на чеке всегда текущая */
    {
        y = ui_scale(14);
        g_app.h_date = create_static(hwnd, L"", IDC_DATE, SS_LEFT | SS_CENTERIMAGE);
        MoveWindow(g_app.h_date, margin, y, field_w, ui_scale(24), TRUE);
        y += ui_scale(24 + 14);
    }

    /* Новая позиция: Название, Кол-во, Цена */
    {
        int gap = ui_scale(8);
        int qty_w = ui_scale(64);
        int price_w = ui_scale(104);
        int name_w = field_w - qty_w - price_w - 2 * gap;
        int name_x = margin;
        int qty_x = name_x + name_w + gap;
        int price_x = qty_x + qty_w + gap;

        MoveWindow(create_static(hwnd, L"Название", IDC_LABEL_BASE + 1, SS_LEFT), name_x, y,
                   name_w, ui_scale(LABEL_H), TRUE);
        MoveWindow(create_static(hwnd, L"Кол-во", IDC_LABEL_BASE + 2, SS_LEFT), qty_x, y, qty_w,
                   ui_scale(LABEL_H), TRUE);
        MoveWindow(create_static(hwnd, L"Цена", IDC_LABEL_BASE + 3, SS_LEFT), price_x, y,
                   price_w, ui_scale(LABEL_H), TRUE);
        y += label_h;

        g_app.h_name = create_edit(hwnd, IDC_NAME, 0);
        SetWindowSubclass(g_app.h_name, field_edit_proc, 0, 0);
        MoveWindow(g_app.h_name, name_x, y, name_w, ui_scale(ROW_H), TRUE);

        g_app.h_qty = create_edit(hwnd, IDC_QTY, ES_NUMBER);
        SetWindowSubclass(g_app.h_qty, field_edit_proc, 0, 0);
        MoveWindow(g_app.h_qty, qty_x, y, qty_w, ui_scale(ROW_H), TRUE);
        SetWindowTextW(g_app.h_qty, L"1");

        g_app.h_price = create_edit(hwnd, IDC_PRICE, 0);
        SetWindowSubclass(g_app.h_price, field_edit_proc, 0, 0);
        MoveWindow(g_app.h_price, price_x, y, price_w, ui_scale(ROW_H), TRUE);
        y += ui_scale(ROW_H + 14);
    }

    /* Список добавленных позиций */
    g_app.h_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT |
                                       LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                                   0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_ITEMS, g_app.inst, NULL);
    ListView_SetExtendedListViewStyle(g_app.h_list,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    init_columns();
    SetWindowSubclass(g_app.h_list, list_proc, 0, 0);
    MoveWindow(g_app.h_list, margin, y, field_w, ui_scale(LIST_H), TRUE);
    y += ui_scale(LIST_H + 10);

    /* Итог */
    g_app.h_total = create_static(hwnd, L"ИТОГО: 0 руб.", IDC_TOTAL, SS_LEFT | SS_CENTERIMAGE);
    MoveWindow(g_app.h_total, margin, y, field_w, ui_scale(28), TRUE);
    y += ui_scale(34);

    /* Кнопка печати */
    g_app.h_btn = CreateWindowExW(0, L"BUTTON", L"Печать  (Ctrl+Enter)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0,
                                  0, hwnd, (HMENU)(INT_PTR)IDC_PRINT_BTN, g_app.inst, NULL);
    MoveWindow(g_app.h_btn, margin, y, ui_scale(220), ui_scale(34), TRUE);
    y += ui_scale(34 + 8);

    /* Подсказки и статус */
    g_app.h_hint = create_static(
        hwnd,
        L"Enter: Название → Кол-во → Цена → добавить.\n"
        L"F2 / двойной клик — изменить, Delete — удалить. Печать — Ctrl+Enter / F5.",
        IDC_HINT, SS_LEFT);
    MoveWindow(g_app.h_hint, margin, y, field_w, ui_scale(48), TRUE);
    y += ui_scale(48 + 4);

    g_app.h_status = create_static(hwnd, L"Готово", IDC_STATUS, SS_LEFT);
    MoveWindow(g_app.h_status, margin, y, field_w, ui_scale(24), TRUE);

    SendMessageW(g_app.h_name, EM_SETLIMITTEXT, 191, 0);
    SendMessageW(g_app.h_qty, EM_SETLIMITTEXT, 4, 0);
    SendMessageW(g_app.h_price, EM_SETLIMITTEXT, 31, 0);

    for (HWND control = GetWindow(hwnd, GW_CHILD); control != NULL;
         control = GetWindow(control, GW_HWNDNEXT)) {
        if (control == g_app.h_total) {
            apply_font(control, g_app.font_total);
        } else if (control == g_app.h_btn || control == g_app.h_date) {
            apply_font(control, g_app.font_ui_bold);
        } else if (control == g_app.h_list) {
            set_list_font();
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
    long long total = 0;
    wchar_t money[64];
    wchar_t line[128];

    for (int i = 0; i < g_app.item_count; i++) {
        total += g_app.items[i].price_kop * g_app.items[i].qty;
    }
    format_money(total, money, 64);
    _snwprintf(line, 128, L"ИТОГО: %ls руб.", money);
    line[127] = L'\0';
    SetWindowTextW(g_app.h_total, line);
}

int ui_get_items(ReceiptItem *out, int *count, long long *total) {
    long long sum = 0;

    if (count != NULL) {
        *count = g_app.item_count;
    }
    for (int i = 0; i < g_app.item_count; i++) {
        if (out != NULL) {
            out[i] = g_app.items[i];
        }
        sum += g_app.items[i].price_kop * g_app.items[i].qty;
    }
    if (total != NULL) {
        *total = sum;
    }
    return g_app.item_count > 0;
}

int ui_handle_enter(void) {
    HWND focus = GetFocus();

    if (focus == g_app.h_name) {
        focus_select(g_app.h_qty);
        return 1;
    }
    if (focus == g_app.h_qty) {
        focus_select(g_app.h_price);
        return 1;
    }
    if (focus == g_app.h_price) {
        ui_add_item();
        return 1;
    }
    if (focus == g_app.h_list) {
        ui_edit_selected();
        return 1;
    }
    return 0;
}

void ui_add_item(void) {
    wchar_t name[192];
    wchar_t qty_text[16];
    wchar_t price_text[64];
    int qty = 1;
    long long price_kop = 0;
    int index;

    get_field_text(g_app.h_name, name, 192);
    if (name[0] == L'\0') {
        ui_set_status(L"Укажите название позиции", STATUS_KIND_ERROR);
        focus_select(g_app.h_name);
        return;
    }
    get_field_text(g_app.h_qty, qty_text, 16);
    if (qty_text[0] != L'\0' && !receipt_parse_qty(qty_text, &qty)) {
        ui_set_status(L"Неверное количество (целое 1..9999)", STATUS_KIND_ERROR);
        focus_select(g_app.h_qty);
        return;
    }
    get_field_text(g_app.h_price, price_text, 64);
    if (price_text[0] == L'\0') {
        ui_set_status(L"Укажите цену", STATUS_KIND_ERROR);
        focus_select(g_app.h_price);
        return;
    }
    if (!receipt_parse_price(price_text, &price_kop)) {
        ui_set_status(L"Неверная цена (например 1250 или 1250,50)", STATUS_KIND_ERROR);
        focus_select(g_app.h_price);
        return;
    }

    if (g_app.editing_index >= 0 && g_app.editing_index < g_app.item_count) {
        index = g_app.editing_index;
        wstr_copy(g_app.items[index].name, 192, name);
        g_app.items[index].qty = qty;
        g_app.items[index].price_kop = price_kop;
        ui_set_status(L"Позиция обновлена", STATUS_KIND_IDLE);
    } else {
        if (g_app.item_count >= RECEIPT_MAX_ITEMS) {
            wchar_t text[128];

            _snwprintf(text, 128, L"Слишком много позиций (максимум %d)",
                       RECEIPT_MAX_ITEMS);
            text[127] = L'\0';
            ui_set_status(text, STATUS_KIND_ERROR);
            return;
        }
        index = g_app.item_count;
        wstr_copy(g_app.items[index].name, 192, name);
        g_app.items[index].qty = qty;
        g_app.items[index].price_kop = price_kop;
        g_app.item_count++;
        ui_set_status(L"Позиция добавлена", STATUS_KIND_IDLE);
    }

    refresh_list();
    ListView_SetItemState(g_app.h_list, index, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(g_app.h_list, index, FALSE);
    reset_fields();
    focus_select(g_app.h_name);
}

void ui_edit_selected(void) {
    int index = ListView_GetNextItem(g_app.h_list, -1, LVNI_SELECTED);
    wchar_t qty[16];
    wchar_t price[64];
    wchar_t text[160];

    if (index < 0 || index >= g_app.item_count) {
        ui_set_status(L"Выберите позицию в списке", STATUS_KIND_IDLE);
        return;
    }
    g_app.editing_index = index;
    SetWindowTextW(g_app.h_name, g_app.items[index].name);
    _snwprintf(qty, 16, L"%d", g_app.items[index].qty);
    qty[15] = L'\0';
    SetWindowTextW(g_app.h_qty, qty);
    format_money(g_app.items[index].price_kop, price, 64);
    SetWindowTextW(g_app.h_price, price);
    _snwprintf(text, 160, L"Правка позиции %d: Enter — сохранить, Esc — отмена",
               index + 1);
    text[159] = L'\0';
    ui_set_status(text, STATUS_KIND_IDLE);
    focus_select(g_app.h_name);
}

void ui_remove_selected(void) {
    int index = ListView_GetNextItem(g_app.h_list, -1, LVNI_SELECTED);

    if (index < 0 || index >= g_app.item_count) {
        ui_set_status(L"Выберите позицию в списке", STATUS_KIND_IDLE);
        return;
    }
    for (int i = index; i < g_app.item_count - 1; i++) {
        g_app.items[i] = g_app.items[i + 1];
    }
    g_app.item_count--;
    if (g_app.editing_index == index) {
        reset_fields();
    } else if (g_app.editing_index > index) {
        g_app.editing_index--;
    }
    refresh_list();
    if (g_app.item_count > 0) {
        int next = index < g_app.item_count ? index : g_app.item_count - 1;

        ListView_SetItemState(g_app.h_list, next, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    ui_set_status(L"Позиция удалена", STATUS_KIND_IDLE);
}
