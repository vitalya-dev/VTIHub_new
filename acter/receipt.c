#include "receipt.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "util.h"

wchar_t g_receipt_font_family[LF_FACESIZE] = L"Terminus (TTF)";

/* --- Размеры и кегли чека --- */
#define COMPANY_PT 10.5
#define SMALL_PT 9.0
#define BODY_PT 10.5
#define TOTAL_PT 12.0
#define MARGIN_X_MM 1.5
#define MARGIN_Y_MM 1.5
#define FEED_MM 10.0

/* ---------- утилиты ---------- */

static int pt_to_px(double pt, int dpi) {
    return (int)(pt * dpi / 72.0 + 0.5);
}

static int mm_to_px(double mm, int dpi) {
    return (int)(mm * dpi / 25.4 + 0.5);
}

static int line_lead(int font_px) {
    int lead = (int)(font_px * 1.25 + 0.5);

    return lead < font_px + 4 ? font_px + 4 : lead;
}

static HFONT make_font(double size_pt, int bold, int dpi) {
    LOGFONTW lf;
    int height = pt_to_px(size_pt, dpi);

    if (height < 1) {
        height = 1;
    }
    ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = -height;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = NONANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_MODERN;
    wstr_copy(lf.lfFaceName, LF_FACESIZE, g_receipt_font_family);
    return CreateFontIndirectW(&lf);
}

static int text_width(HDC dc, HFONT font, const wchar_t *text, int len) {
    HGDIOBJ old;
    SIZE size = {0, 0};

    if (text == NULL || len <= 0) {
        return 0;
    }
    old = SelectObject(dc, font);
    GetTextExtentPoint32W(dc, text, len, &size);
    SelectObject(dc, old);
    return size.cx;
}

static void draw_text(HDC dc, HFONT font, int x, int y, const wchar_t *text, int len) {
    HGDIOBJ old;

    if (text == NULL || len <= 0) {
        return;
    }
    old = SelectObject(dc, font);
    TextOutW(dc, x, y, text, len);
    SelectObject(dc, old);
}

/* ---------- разбор денег и позиций ---------- */

void format_money(long long kop, wchar_t *out, int cch) {
    wchar_t digits[32];
    wchar_t tmp[64];
    int n = 0;
    int t = 0;
    long long rub = kop / 100;
    int frac = (int)(kop % 100);

    if (out == NULL || cch <= 0) {
        return;
    }
    if (kop < 0) {
        kop = -kop;
        rub = kop / 100;
        frac = (int)(kop % 100);
        tmp[t++] = L'-';
    }
    if (rub == 0) {
        digits[n++] = L'0';
    } else {
        while (rub > 0 && n < 30) {
            digits[n++] = (wchar_t)(L'0' + (int)(rub % 10));
            rub /= 10;
        }
    }
    for (int i = n - 1; i >= 0; i--) {
        int placed = n - 1 - i;

        if (placed > 0 && (i + 1) % 3 == 0) {
            tmp[t++] = L' ';
        }
        tmp[t++] = digits[i];
    }
    if (frac != 0) {
        tmp[t++] = L'.';
        tmp[t++] = (wchar_t)(L'0' + frac / 10);
        tmp[t++] = (wchar_t)(L'0' + frac % 10);
    }
    tmp[t] = L'\0';
    wstr_copy(out, (size_t)cch, tmp);
}

static int is_space_w(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x00A0;
}

int receipt_parse_price(const wchar_t *raw, long long *out_kop) {
    wchar_t buf[64];
    int n = 0;
    int seen_dot = 0;
    long long rub = 0;
    int frac = 0;
    int frac_digits = 0;
    int i;

    if (raw == NULL || out_kop == NULL) {
        return 0;
    }
    for (i = 0; raw[i] != L'\0' && n < 63; i++) {
        wchar_t c = raw[i];

        if (is_space_w(c)) {
            continue;
        }
        if (c >= L'0' && c <= L'9') {
            buf[n++] = c;
        } else if (c == L',' || c == L'.') {
            if (seen_dot) {
                return 0;
            }
            seen_dot = 1;
            buf[n++] = L'.';
        } else if (c == L'р' || c == L'Р' || c == L'у' || c == L'У' || c == L'б' ||
                   c == L'Б' || c == L'\u20BD') {
            /* суффикс «руб.» / «₽» — пропускаем */
        } else {
            return 0;
        }
    }
    if (n == 0) {
        return 0;
    }
    i = 0;
    if (buf[0] == L'.') {
        return 0;
    }
    while (i < n && buf[i] != L'.') {
        if (rub > 1000000000LL) {
            return 0;
        }
        rub = rub * 10 + (buf[i] - L'0');
        i++;
    }
    if (i < n && buf[i] == L'.') {
        i++;
        while (i < n) {
            if (frac_digits < 2) {
                frac = frac * 10 + (buf[i] - L'0');
                frac_digits++;
            }
            i++;
        }
        while (frac_digits < 2) {
            frac *= 10;
            frac_digits++;
        }
    }
    *out_kop = rub * 100 + frac;
    return 1;
}

int receipt_parse_qty(const wchar_t *raw, int *out_qty) {
    long value = 0;
    int digits = 0;
    int i;

    if (raw == NULL || out_qty == NULL) {
        return 0;
    }
    for (i = 0; raw[i] != L'\0'; i++) {
        wchar_t c = raw[i];

        if (is_space_w(c)) {
            continue;
        }
        if (c < L'0' || c > L'9') {
            return 0;
        }
        if (digits > 5) {
            return 0;
        }
        value = value * 10 + (c - L'0');
        digits++;
    }
    if (digits == 0 || value < 1 || value > 9999) {
        return 0;
    }
    *out_qty = (int)value;
    return 1;
}

static int is_line_empty(const wchar_t *s) {
    while (*s != L'\0') {
        if (!is_space_w(*s)) {
            return 0;
        }
        s++;
    }
    return 1;
}

/* Ищет последний разделитель позиции: '|' обрабатывается отдельно. */
static int find_last_sep(const wchar_t *line, int *pos) {
    int i = (int)wcslen(line) - 1;

    for (; i >= 0; i--) {
        wchar_t c = line[i];

        if (c == L'-' || c == L'\u2013' || c == L'\u2014' || c == L'=') {
            *pos = i;
            return 1;
        }
    }
    return 0;
}

int receipt_parse_items(const wchar_t *text, ReceiptItem *items, int max_items,
                        int *out_count, long long *out_total, wchar_t *err, int err_cch) {
    wchar_t line[512];
    int line_no = 0;
    int count = 0;
    long long total = 0;
    const wchar_t *p;

    if (err != NULL && err_cch > 0) {
        err[0] = L'\0';
    }
    if (out_count != NULL) {
        *out_count = 0;
    }
    if (out_total != NULL) {
        *out_total = 0;
    }
    if (text == NULL || items == NULL || out_count == NULL || out_total == NULL ||
        max_items <= 0) {
        return 0;
    }

    p = text;
    while (*p != L'\0') {
        int len = 0;
        wchar_t *name;
        wchar_t *qty_str = NULL;
        wchar_t *price_str = NULL;
        int qty = 1;
        long long price_kop = 0;
        ReceiptItem *item;
        wchar_t *sep;

        while (*p != L'\0' && *p != L'\n' && len < 511) {
            line[len++] = *p++;
        }
        if (*p == L'\n') {
            p++;
        }
        line[len] = L'\0';
        wstr_strip_cr(line);
        line_no++;
        if (is_line_empty(line)) {
            continue;
        }
        wstr_trim(line);

        sep = wcschr(line, L'|');
        if (sep != NULL) {
            wchar_t *rest;

            *sep = L'\0';
            name = line;
            rest = sep + 1;
            sep = wcschr(rest, L'|');
            if (sep != NULL) {
                *sep = L'\0';
                qty_str = rest;
                price_str = sep + 1;
                if (wcschr(price_str, L'|') != NULL) {
                    if (err != NULL && err_cch > 0) {
                        _snwprintf(err, (size_t)err_cch,
                                   L"Строка %d: слишком много полей (максимум 3)", line_no);
                        err[err_cch - 1] = L'\0';
                    }
                    return 0;
                }
            } else {
                price_str = rest;
            }
            wstr_trim(name);
            if (qty_str != NULL) {
                wstr_trim(qty_str);
            }
            wstr_trim(price_str);
        } else {
            int sep_pos = 0;

            if (!find_last_sep(line, &sep_pos)) {
                if (err != NULL && err_cch > 0) {
                    _snwprintf(err, (size_t)err_cch,
                               L"Строка %d: нужна цена (Название | Цена или Название - Цена)",
                               line_no);
                    err[err_cch - 1] = L'\0';
                }
                return 0;
            }
            line[sep_pos] = L'\0';
            name = line;
            price_str = line + sep_pos + 1;
            wstr_trim(name);
            wstr_trim(price_str);
        }

        if (name[0] == L'\0') {
            if (err != NULL && err_cch > 0) {
                _snwprintf(err, (size_t)err_cch, L"Строка %d: пустое название", line_no);
                err[err_cch - 1] = L'\0';
            }
            return 0;
        }
        if (wcslen(name) >= 192) {
            if (err != NULL && err_cch > 0) {
                _snwprintf(err, (size_t)err_cch, L"Строка %d: слишком длинное название", line_no);
                err[err_cch - 1] = L'\0';
            }
            return 0;
        }
        if (qty_str != NULL && qty_str[0] != L'\0') {
            if (!receipt_parse_qty(qty_str, &qty)) {
                if (err != NULL && err_cch > 0) {
                    _snwprintf(err, (size_t)err_cch, L"Строка %d: неверное количество", line_no);
                    err[err_cch - 1] = L'\0';
                }
                return 0;
            }
        }
        if (price_str == NULL || price_str[0] == L'\0' ||
            !receipt_parse_price(price_str, &price_kop)) {
            if (err != NULL && err_cch > 0) {
                _snwprintf(err, (size_t)err_cch, L"Строка %d: не удалось разобрать цену «%ls»",
                           line_no, price_str != NULL ? price_str : L"");
                err[err_cch - 1] = L'\0';
            }
            return 0;
        }
        if (count >= max_items) {
            if (err != NULL && err_cch > 0) {
                _snwprintf(err, (size_t)err_cch, L"Слишком много позиций (максимум %d)",
                           max_items);
                err[err_cch - 1] = L'\0';
            }
            return 0;
        }
        item = &items[count];
        ZeroMemory(item, sizeof(*item));
        wstr_copy(item->name, 192, name);
        item->qty = qty;
        item->price_kop = price_kop;
        total += price_kop * qty;
        count++;
    }

    if (count == 0) {
        if (err != NULL && err_cch > 0) {
            wstr_copy(err, (size_t)err_cch, L"Добавьте хотя бы одну позицию");
        }
        return 0;
    }
    *out_count = count;
    *out_total = total;
    return 1;
}

/* ---------- вёрстка чека ---------- */

typedef struct {
    int start;
    int len;
} WrapLine;

typedef struct {
    HDC dc;
    const Receipt *r;
    const Config *cfg;
    int dpi;
    int left;
    int right;
    int y;
    BOOL draw;
    HFONT company;
    HFONT body;
    HFONT body_bold;
    HFONT small;
    HFONT total;
} Layout;

static void emit_line(WrapLine *lines, int *count, int cap, int start, int len) {
    if (len > 0 && *count < cap) {
        lines[*count].start = start;
        lines[*count].len = len;
        (*count)++;
    }
}

static void hard_split(HDC dc, HFONT font, const wchar_t *text, int start, int end,
                       int max_width, WrapLine *lines, int *count, int cap) {
    int seg = start;

    while (seg < end) {
        int q = seg + 1;

        while (q < end && text_width(dc, font, text + seg, q + 1 - seg) <= max_width) {
            q++;
        }
        emit_line(lines, count, cap, seg, q - seg);
        seg = q;
    }
}

static int wrap_text(HDC dc, HFONT font, const wchar_t *text, int max_width,
                     WrapLine *lines, int cap) {
    int count = 0;
    int len = (int)wcslen(text);
    int i = 0;
    int line_start = -1;
    int line_end = -1;

    if (max_width < 1) {
        max_width = 1;
    }
    while (i < len) {
        wchar_t c = text[i];

        if (c == L'\n' || c == L'\r') {
            if (line_start >= 0) {
                emit_line(lines, &count, cap, line_start, line_end - line_start);
                line_start = -1;
                line_end = -1;
            }
            i++;
            continue;
        }
        if (c == L' ' || c == L'\t') {
            i++;
            continue;
        }
        {
            int word_start = i;
            int word_end;
            int word_w;

            while (i < len && text[i] != L' ' && text[i] != L'\t' && text[i] != L'\n' &&
                   text[i] != L'\r') {
                i++;
            }
            word_end = i;
            word_w = text_width(dc, font, text + word_start, word_end - word_start);

            if (line_start < 0) {
                if (word_w <= max_width) {
                    line_start = word_start;
                    line_end = word_end;
                } else {
                    hard_split(dc, font, text, word_start, word_end, max_width, lines, &count,
                               cap);
                }
            } else if (text_width(dc, font, text + line_start, word_end - line_start) <=
                       max_width) {
                line_end = word_end;
            } else {
                emit_line(lines, &count, cap, line_start, line_end - line_start);
                line_start = -1;
                line_end = -1;
                if (word_w <= max_width) {
                    line_start = word_start;
                    line_end = word_end;
                } else {
                    hard_split(dc, font, text, word_start, word_end, max_width, lines, &count,
                               cap);
                }
            }
        }
    }
    if (line_start >= 0) {
        emit_line(lines, &count, cap, line_start, line_end - line_start);
    }
    return count;
}

static void put_text(Layout *L, HFONT font, int x, int y, const wchar_t *text, int len) {
    if (L->draw) {
        draw_text(L->dc, font, x, y, text, len);
    }
}

static void put_centered(Layout *L, HFONT font, int y, const wchar_t *text, int len) {
    int w = text_width(L->dc, font, text, len);
    int x = L->left + (L->right - L->left - w) / 2;

    put_text(L, font, x, y, text, len);
}

static void put_right(Layout *L, HFONT font, int y, const wchar_t *text, int len) {
    int w = text_width(L->dc, font, text, len);

    put_text(L, font, L->right - w, y, text, len);
}

static void wrapped_centered(Layout *L, HFONT font, const wchar_t *text, int lead) {
    wchar_t buf[512];
    WrapLine lines[64];
    int count;

    if (text == NULL) {
        return;
    }
    wstr_copy(buf, sizeof(buf) / sizeof(buf[0]), text);
    wstr_trim(buf);
    if (buf[0] == L'\0') {
        return;
    }
    count = wrap_text(L->dc, font, buf, L->right - L->left, lines, 64);
    for (int i = 0; i < count; i++) {
        put_centered(L, font, L->y, buf + lines[i].start, lines[i].len);
        L->y += lead;
    }
}

static void wrapped_left(Layout *L, HFONT font, const wchar_t *text, int lead) {
    wchar_t buf[512];
    WrapLine lines[64];
    int count;

    if (text == NULL) {
        return;
    }
    wstr_copy(buf, sizeof(buf) / sizeof(buf[0]), text);
    wstr_trim(buf);
    if (buf[0] == L'\0') {
        return;
    }
    count = wrap_text(L->dc, font, buf, L->right - L->left, lines, 64);
    for (int i = 0; i < count; i++) {
        put_text(L, font, L->left, L->y, buf + lines[i].start, lines[i].len);
        L->y += lead;
    }
}

static void separator(Layout *L) {
    int dash = mm_to_px(0.9, L->dpi);
    int gap = mm_to_px(0.7, L->dpi);
    int h = L->dpi >= 150 ? 2 : 1;
    int y = L->y + mm_to_px(0.5, L->dpi);
    int x;

    if (dash < 2) {
        dash = 2;
    }
    if (gap < 2) {
        gap = 2;
    }
    if (L->draw) {
        for (x = L->left; x < L->right; x += dash + gap) {
            RECT r;

            r.left = x;
            r.right = x + dash < L->right ? x + dash : L->right;
            r.top = y;
            r.bottom = y + h;
            FillRect(L->dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
        }
    }
    L->y += mm_to_px(2.0, L->dpi);
}

static int layout_run(HDC dc, const Receipt *r, const Config *cfg, int dpi, int width,
                      BOOL draw) {
    Layout L;
    int body_px = pt_to_px(BODY_PT, dpi);
    int small_px = pt_to_px(SMALL_PT, dpi);
    int company_px = pt_to_px(COMPANY_PT, dpi);
    int total_px = pt_to_px(TOTAL_PT, dpi);
    int body_lead = line_lead(body_px);
    int small_lead = line_lead(small_px);
    int company_lead = line_lead(company_px);
    int total_lead = line_lead(total_px);
    int content_w;

    ZeroMemory(&L, sizeof(L));
    L.dc = dc;
    L.r = r;
    L.cfg = cfg;
    L.dpi = dpi;
    L.draw = draw;
    L.left = mm_to_px(MARGIN_X_MM, dpi);
    L.right = width - mm_to_px(MARGIN_X_MM, dpi);
    L.y = mm_to_px(MARGIN_Y_MM, dpi);
    content_w = L.right - L.left;
    if (content_w < 40) {
        return 0;
    }

    L.company = make_font(COMPANY_PT, 1, dpi);
    L.body = make_font(BODY_PT, 0, dpi);
    L.body_bold = make_font(BODY_PT, 1, dpi);
    L.small = make_font(SMALL_PT, 0, dpi);
    L.total = make_font(TOTAL_PT, 1, dpi);

    if (draw) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
    }

    /* Шапка */
    wrapped_centered(&L, L.company, cfg != NULL ? cfg->company : L"", company_lead);
    wrapped_centered(&L, L.small, cfg != NULL ? cfg->address : L"", small_lead);
    wrapped_centered(&L, L.small, cfg != NULL ? cfg->phone : L"", small_lead);
    L.y += mm_to_px(1.0, dpi);
    separator(&L);

    /* Дата */
    if (r->date[0] != L'\0') {
        wrapped_left(&L, L.body, r->date, body_lead);
    }
    separator(&L);

    /* Позиции */
    for (int i = 0; i < r->item_count; i++) {
        const ReceiptItem *item = &r->items[i];
        wchar_t display[256];
        wchar_t price[64];
        WrapLine lines[32];
        int count;
        int price_w;
        int avail;

        if (item->qty > 1) {
            _snwprintf(display, 256, L"%ls x%d", item->name, item->qty);
        } else {
            wstr_copy(display, 256, item->name);
        }
        display[255] = L'\0';
        format_money(item->price_kop * item->qty, price, 64);
        price_w = text_width(dc, L.body, price, (int)wcslen(price));
        avail = content_w - price_w - mm_to_px(2.0, dpi);
        if (avail < content_w / 3) {
            avail = content_w / 3;
        }
        count = wrap_text(dc, L.body, display, avail, lines, 32);
        for (int line = 0; line < count; line++) {
            put_text(&L, L.body, L.left, L.y, display + lines[line].start, lines[line].len);
            if (line == 0) {
                put_right(&L, L.body_bold, L.y, price, (int)wcslen(price));
            }
            L.y += body_lead;
        }
        L.y += mm_to_px(0.6, dpi);
    }
    separator(&L);

    /* Итог */
    {
        wchar_t total_str[64];
        wchar_t right[96];
        HFONT tf = L.total;
        int lead = total_lead;
        int lw;
        int rw;
        int gap = mm_to_px(2.0, dpi);

        format_money(r->total_kop, total_str, 64);
        _snwprintf(right, 96, L"%ls руб.", total_str);
        right[95] = L'\0';
        lw = text_width(dc, tf, L"ИТОГО:", 6);
        rw = text_width(dc, tf, right, (int)wcslen(right));
        if (lw + rw + gap > content_w) {
            wstr_copy(right, 96, total_str);
            rw = text_width(dc, tf, right, (int)wcslen(right));
            if (lw + rw + gap > content_w) {
                tf = L.body_bold;
                lead = body_lead;
                lw = text_width(dc, tf, L"ИТОГО:", 6);
                rw = text_width(dc, tf, right, (int)wcslen(right));
                if (lw + rw + gap > content_w) {
                    _snwprintf(right, 96, L"%ls руб.", total_str);
                    right[95] = L'\0';
                }
            }
        }
        put_text(&L, tf, L.left, L.y, L"ИТОГО:", 6);
        put_right(&L, tf, L.y, right, (int)wcslen(right));
        L.y += lead;
    }

    /* Подвал */
    if (cfg != NULL && cfg->footer[0] != L'\0') {
        L.y += mm_to_px(1.0, dpi);
        wrapped_centered(&L, L.small, cfg->footer, small_lead);
    }

    /* Запас на отрыв ленты */
    L.y += mm_to_px(FEED_MM, dpi);

    DeleteObject(L.company);
    DeleteObject(L.body);
    DeleteObject(L.body_bold);
    DeleteObject(L.small);
    DeleteObject(L.total);
    return L.y;
}

int receipt_layout(HDC dc, const Receipt *r, const Config *cfg, int dpi, int width, BOOL draw) {
    if (dc == NULL || r == NULL) {
        return 0;
    }
    if (dpi <= 0) {
        dpi = 180;
    }
    return layout_run(dc, r, cfg, dpi, width, draw);
}

int receipt_load_fonts(HINSTANCE inst) {
    HRSRC regular_info;
    HRSRC bold_info;
    HGLOBAL regular_handle;
    HGLOBAL bold_handle;
    void *regular;
    void *bold;
    DWORD regular_size;
    DWORD bold_size;
    DWORD loaded = 0;

    regular_info = FindResourceW(inst, MAKEINTRESOURCEW(1), RT_RCDATA);
    bold_info = FindResourceW(inst, MAKEINTRESOURCEW(2), RT_RCDATA);
    if (regular_info == NULL || bold_info == NULL) {
        wstr_copy(g_receipt_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }

    regular_handle = LoadResource(inst, regular_info);
    bold_handle = LoadResource(inst, bold_info);
    regular = LockResource(regular_handle);
    bold = LockResource(bold_handle);
    regular_size = SizeofResource(inst, regular_info);
    bold_size = SizeofResource(inst, bold_info);
    if (regular == NULL || bold == NULL || regular_size == 0 || bold_size == 0) {
        wstr_copy(g_receipt_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }

    if (AddFontMemResourceEx(regular, regular_size, NULL, &loaded) == NULL ||
        AddFontMemResourceEx(bold, bold_size, NULL, &loaded) == NULL) {
        wstr_copy(g_receipt_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }
    return 1;
}
