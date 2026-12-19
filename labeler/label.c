#include "label.h"

#include <math.h>
#include <stdio.h>
#include <wchar.h>

#include "phone.h"
#include "qrcodegen.h"
#include "util.h"

wchar_t g_label_font_family[LF_FACESIZE] = L"Terminus (TTF)";

/* --- Геометрия этикетки, мм. Источник: vtihub/label.py --- */
#define LABEL_W_MM 57.0
#define LABEL_H_MM 40.0
#define HEADER_H_MM 14.0
#define QR_SIZE_MM 11.0
#define QR_LEFT_MM 1.5
/* QR по центру шапки: сверху и снизу одинаковый отступ. При 13 мм код
 * прижимался к краю на 0.5 мм и на печати обрезался сверху. */
#define QR_TOP_MM ((HEADER_H_MM - QR_SIZE_MM) / 2.0)
#define HEADER_TEXT_X_MM 15.0
#define HEADER_PAD_MM 1.0
#define BODY_PAD_X_MM 2.0
#define BODY_PAD_Y_MM 1.0
#define BODY_TOP_MM (HEADER_H_MM + BODY_PAD_Y_MM)

/* --- Кегли и интерлиньяж, pt. Источник: vtihub/label.py --- */
#define TITLE_PT 12.0
/* Адрес и телефон в шапке: 9 pt Terminus шире поля шапки, «Керчь» уезжала
 * за правый край. 7.5 pt укладывается с запасом. */
#define HEADER_TEXT_PT 7.5
#define SMALL_PT 9.0
#define PHONE_PT 15.0
#define PHONE_LEADING_PT 18.0
/* В PDF-версии spaceAfter у телефона фактически не применяется — сверено
 * по координатам текста в test_label.pdf. */
#define PHONE_SPACE_AFTER_MM 0.0
#define INFO_LEADING_PT 9.0
#define DESC_MAX_LINES 32


static double pt_to_mm(double pt) {
    return pt * 25.4 / 72.0;
}

static int mm_to_px(double mm, int dpi) {
    return (int)lround(mm * dpi / 25.4);
}

static int pt_to_px(double pt, int dpi) {
    return (int)lround(pt * dpi / 72.0);
}

/* ReportLab оставляет над глифами часть строки (аскент). GDI с DT_TOP
 * прижимает текст к верху, поэтому компенсируем по эталону. */
static int text_offset(double size_pt, int dpi) {
    return pt_to_px(size_pt * 0.167, dpi);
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
    wstr_copy(lf.lfFaceName, LF_FACESIZE, g_label_font_family);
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

static void draw_text_len(HDC dc, HFONT font, int x, int y, const wchar_t *text, int len) {
    HGDIOBJ old;
    RECT rect;

    if (text == NULL || len <= 0) {
        return;
    }
    rect.left = x;
    rect.top = y;
    rect.right = x + 10000;
    rect.bottom = y + 1000;
    old = SelectObject(dc, font);
    DrawTextW(dc, text, len, &rect, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void draw_text(HDC dc, HFONT font, int x, int y, const wchar_t *text) {
    draw_text_len(dc, font, x, y, text, (int)wcslen(text));
}

/* Как draw_text, но с обрезкой по правой границе и многоточием: текст не
 * должен вылезать за край этикетки. */
static void draw_text_fit(HDC dc, HFONT font, int x, int y, int right,
                          const wchar_t *text) {
    wchar_t buffer[256];
    const wchar_t ellipsis = L'\u2026';
    int avail = right - x;
    int len;

    if (text == NULL) {
        return;
    }
    wstr_copy(buffer, sizeof(buffer) / sizeof(buffer[0]), text);
    len = (int)wcslen(buffer);
    if (text_width(dc, font, buffer, len) > avail) {
        int ellipsis_width = text_width(dc, font, &ellipsis, 1);

        while (len > 0 && text_width(dc, font, buffer, len) + ellipsis_width > avail) {
            len--;
        }
        buffer[len] = ellipsis;
        buffer[len + 1] = L'\0';
        len++;
    }
    draw_text_len(dc, font, x, y, buffer, len);
}

typedef struct {
    int start;
    int len;
} Line;

/* Жадный перенос по словам. Первая строка уже, потому что в ней жирный
 * префикс "Описание: ". Возвращает число строк. */
static int layout_lines(HDC dc, const wchar_t *text, HFONT font, int first_width,
                        int rest_width, Line *lines, int capacity) {
    int len = (int)wcslen(text);
    int count = 0;
    int i = 0;

    while (i < len && count < capacity) {
        int line_start;
        int line_end;
        int j;
        int avail;

        while (i < len && text[i] == L' ') {
            i++;
        }
        if (i >= len) {
            break;
        }
        avail = (count == 0) ? first_width : rest_width;
        line_start = i;
        line_end = i;
        j = i;

        while (j < len) {
            int word_end;

            while (j < len && text[j] == L' ') {
                j++;
            }
            if (j >= len || text[j] == L'\n') {
                break;
            }
            while (j < len && text[j] != L' ' && text[j] != L'\n') {
                j++;
            }
            word_end = j;
            if (text_width(dc, font, text + line_start, word_end - line_start) <= avail) {
                line_end = word_end;
            } else {
                if (line_end == line_start) {
                    /* Слово шире строки — режем принудительно. */
                    line_end = word_end;
                }
                break;
            }
        }

        while (line_end > line_start && text[line_end - 1] == L' ') {
            line_end--;
        }
        lines[count].start = line_start;
        lines[count].len = line_end - line_start;
        count++;

        i = line_end;
        if (i < len && text[i] == L'\n') {
            i++;
        }
        if (i <= line_start) {
            i = line_start + 1;
        }
    }

    return count;
}

static void draw_prefixed(HDC dc, HFONT bold, HFONT regular, int x, int y,
                          const wchar_t *prefix, const wchar_t *value) {
    int prefix_width = text_width(dc, bold, prefix, (int)wcslen(prefix));

    draw_text(dc, bold, x, y, prefix);
    draw_text(dc, regular, x + prefix_width, y, value);
}

/* Как draw_prefixed, но значение обрезается по ширине строки с многоточием. */
static void draw_prefixed_fit(HDC dc, HFONT bold, HFONT regular, int x, int y, int right,
                              const wchar_t *prefix, const wchar_t *value) {
    int prefix_width = text_width(dc, bold, prefix, (int)wcslen(prefix));
    int avail = right - (x + prefix_width);
    wchar_t buffer[256];
    const wchar_t ellipsis = L'\u2026';
    int len;

    draw_text(dc, bold, x, y, prefix);
    if (value == NULL) {
        return;
    }
    wstr_copy(buffer, sizeof(buffer) / sizeof(buffer[0]), value);
    len = (int)wcslen(buffer);

    if (text_width(dc, regular, buffer, len) > avail) {
        int ellipsis_width = text_width(dc, regular, &ellipsis, 1);

        while (len > 0 && text_width(dc, regular, buffer, len) + ellipsis_width > avail) {
            len--;
        }
        buffer[len] = ellipsis;
        buffer[len + 1] = L'\0';
        len++;
    }
    draw_text_len(dc, regular, x + prefix_width, y, buffer, len);
}

static void draw_description(HDC dc, const wchar_t *description, int dpi) {
    static const double sizes[] = {10.5, 9.0};
    static const wchar_t *prefix = L"Описание: ";
    int left = mm_to_px(BODY_PAD_X_MM, dpi);
    int right = mm_to_px(LABEL_W_MM - BODY_PAD_X_MM, dpi);
    int width = right - left;
    double top_mm = BODY_TOP_MM + pt_to_mm(PHONE_LEADING_PT) + PHONE_SPACE_AFTER_MM +
                    pt_to_mm(INFO_LEADING_PT) * 2;
    int top = mm_to_px(top_mm, dpi);
    int bottom = mm_to_px(LABEL_H_MM - BODY_PAD_Y_MM, dpi);
    int avail = bottom - top;
    int prefix_len = (int)wcslen(prefix);
    Line lines[DESC_MAX_LINES];
    size_t size_index;

    for (size_index = 0; size_index < sizeof(sizes) / sizeof(sizes[0]); size_index++) {
        double size = sizes[size_index];
        HFONT regular = make_font(size, 0, dpi);
        HFONT bold = make_font(size, 1, dpi);
        int lead = pt_to_px(size + 0.5, dpi);
        int prefix_width = text_width(dc, bold, prefix, prefix_len);
        int first_width = width - prefix_width;
        int count;

        if (first_width < width / 2) {
            first_width = width / 2;
        }
        count = layout_lines(dc, description, regular, first_width, width, lines,
                             DESC_MAX_LINES);

        if ((count == 0 ? lead : count * lead) <= avail) {
            int y = top + text_offset(size, dpi);

            draw_text(dc, bold, left, y, prefix);
            for (int i = 0; i < count; i++) {
                int x = (i == 0) ? left + prefix_width : left;
                draw_text_len(dc, regular, x, y, description + lines[i].start,
                              lines[i].len);
                y += lead;
            }
            DeleteObject(regular);
            DeleteObject(bold);
            return;
        }
        DeleteObject(regular);
        DeleteObject(bold);
    }

    /* Не влезло даже 9 pt — обрезаем с многоточием, как _fit_description. */
    {
        double size = sizes[sizeof(sizes) / sizeof(sizes[0]) - 1];
        HFONT regular = make_font(size, 0, dpi);
        HFONT bold = make_font(size, 1, dpi);
        int lead = pt_to_px(size + 0.5, dpi);
        int prefix_width = text_width(dc, bold, prefix, prefix_len);
        int first_width = width - prefix_width;
        int max_lines = avail / (lead > 0 ? lead : 1);
        int text_len = (int)wcslen(description);
        int best = 0;
        int low = 0;
        int high = text_len;
        wchar_t buffer[2048];

        if (text_len > 2047) {
            text_len = 2047;
            high = text_len;
        }

        if (first_width < width / 2) {
            first_width = width / 2;
        }
        if (max_lines < 1) {
            max_lines = 1;
        }

        while (low <= high) {
            int middle = (low + high) / 2;
            int count;

            wstr_copy(buffer, 2048, description);
            buffer[middle] = L'\0';
            wstr_trim(buffer);
            if (middle < text_len) {
                size_t used = wcslen(buffer);
                if (used + 1 < 2048) {
                    buffer[used] = L'\u2026';
                    buffer[used + 1] = L'\0';
                }
            }
            count = layout_lines(dc, buffer, regular, first_width, width, lines,
                                 DESC_MAX_LINES);
            if (count <= max_lines) {
                best = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }

        wstr_copy(buffer, 2048, description);
        buffer[best] = L'\0';
        wstr_trim(buffer);
        if (best < text_len) {
            size_t used = wcslen(buffer);
            if (used + 1 < 2048) {
                buffer[used] = L'\u2026';
                buffer[used + 1] = L'\0';
            }
        }

        {
            int count = layout_lines(dc, buffer, regular, first_width, width, lines,
                                     DESC_MAX_LINES);
            int y = top + text_offset(size, dpi);

            draw_text(dc, bold, left, y, prefix);
            for (int i = 0; i < count; i++) {
                int x = (i == 0) ? left + prefix_width : left;
                draw_text_len(dc, regular, x, y, buffer + lines[i].start, lines[i].len);
                y += lead;
            }
        }
        DeleteObject(regular);
        DeleteObject(bold);
    }
}

static void draw_qr(HDC dc, const wchar_t *phone, int dpi) {
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
    wchar_t text[64];
    char utf8[128];
    int total;
    int x0;
    int y0;
    int size;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);

    phone_qr_text(phone, text, 64);
    if (text[0] == L'\0') {
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), NULL, NULL) <= 0) {
        return;
    }
    if (!qrcodegen_encodeText(utf8, temp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
        return;
    }

    size = qrcodegen_getSize(qr);
    total = mm_to_px(QR_SIZE_MM, dpi);
    x0 = mm_to_px(QR_LEFT_MM, dpi);
    y0 = mm_to_px(QR_TOP_MM, dpi);

    /* Края модулей считаем дробно, чтобы QR занял ровно 13 мм: целый размер
     * модуля даёт «дыру» до 2 мм, и код хуже сканируется. */
    for (int y = 0; y < size; y++) {
        int top = y0 + (int)lround((double)y * total / size);
        int bottom = y0 + (int)lround((double)(y + 1) * total / size);

        for (int x = 0; x < size; x++) {
            if (qrcodegen_getModule(qr, x, y)) {
                RECT r;
                r.left = x0 + (int)lround((double)x * total / size);
                r.top = top;
                r.right = x0 + (int)lround((double)(x + 1) * total / size);
                r.bottom = bottom;
                FillRect(dc, &r, black);
            }
        }
    }
}

void label_draw(HDC dc, const LabelData *data, int dpi) {
    int width = mm_to_px(LABEL_W_MM, dpi);
    int height = mm_to_px(LABEL_H_MM, dpi);
    int header_x = mm_to_px(HEADER_TEXT_X_MM + HEADER_PAD_MM, dpi);
    int header_right = mm_to_px(LABEL_W_MM - HEADER_PAD_MM, dpi);
    int header_y = mm_to_px(HEADER_PAD_MM, dpi);
    int body_top = mm_to_px(BODY_TOP_MM, dpi);
    int body_left = mm_to_px(BODY_PAD_X_MM, dpi);
    int separator_y = mm_to_px(HEADER_H_MM, dpi);
    int separator_h;
    HFONT title;
    HFONT header_text;
    HFONT small;
    HFONT phone;
    HFONT info_bold;
    HFONT info;
    RECT page;
    RECT separator;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);

    if (dc == NULL || data == NULL) {
        return;
    }
    if (dpi <= 0) {
        dpi = 203;
    }

    page.left = 0;
    page.top = 0;
    page.right = width;
    page.bottom = height;
    FillRect(dc, &page, (HBRUSH)GetStockObject(WHITE_BRUSH));

    /* Не даём тексту вылезти за пределы этикетки на соседние поля. */
    SaveDC(dc);
    IntersectClipRect(dc, 0, 0, width, height);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));

    title = make_font(TITLE_PT, 1, dpi);
    header_text = make_font(HEADER_TEXT_PT, 0, dpi);
    small = make_font(SMALL_PT, 0, dpi);
    phone = make_font(PHONE_PT, 1, dpi);
    info_bold = make_font(SMALL_PT, 1, dpi);
    info = make_font(SMALL_PT, 0, dpi);

    /* Шапка: три строки, как Paragraph'ы в label.py. */
    draw_text(dc, title, header_x, header_y + text_offset(TITLE_PT, dpi),
              L"ООО \u00ABВТИ\u00BB");
    header_y += pt_to_px(TITLE_PT, dpi);
    draw_text_fit(dc, header_text, header_x, header_y + text_offset(HEADER_TEXT_PT, dpi),
                  header_right, L"ул Советская 26, г. Керчь");
    header_y += pt_to_px(HEADER_TEXT_PT, dpi);
    draw_text_fit(dc, header_text, header_x, header_y + text_offset(HEADER_TEXT_PT, dpi),
                  header_right, L"8 (978) 762-89-67");

    /* Разделитель шапки. */
    separator_h = pt_to_px(0.5, dpi);
    if (separator_h < 1) {
        separator_h = 1;
    }
    separator.left = 0;
    separator.top = separator_y;
    separator.right = width;
    separator.bottom = separator_y + separator_h;
    FillRect(dc, &separator, black);

    draw_qr(dc, data->phone, dpi);

    /* Тело: телефон по центру, затем две строки и описание. */
    {
        HGDIOBJ previous;
        RECT r;
        r.left = body_left;
        r.top = body_top + text_offset(PHONE_PT, dpi);
        r.right = mm_to_px(LABEL_W_MM - BODY_PAD_X_MM, dpi);
        r.bottom = r.top + pt_to_px(PHONE_LEADING_PT, dpi);
        previous = SelectObject(dc, phone);
        DrawTextW(dc, data->phone, -1, &r, DT_TOP | DT_SINGLELINE | DT_CENTER | DT_NOPREFIX);
        SelectObject(dc, previous);
    }

    {
        int y = body_top + pt_to_px(PHONE_LEADING_PT, dpi) +
                mm_to_px(PHONE_SPACE_AFTER_MM, dpi);
        int step = pt_to_px(INFO_LEADING_PT, dpi);

        const wchar_t *client = (data->client_name != NULL && data->client_name[0] != L'\0')
                                    ? data->client_name
                                    : L"\u2014";
        const wchar_t *client_prefix =
            (data->client_prefix != NULL && data->client_prefix[0] != L'\0')
                ? data->client_prefix
                : L"Клиент: ";

        draw_prefixed_fit(dc, info_bold, info, body_left, y + text_offset(SMALL_PT, dpi),
                          mm_to_px(LABEL_W_MM - BODY_PAD_X_MM, dpi), client_prefix, client);
        y += step;
        draw_prefixed(dc, info_bold, info, body_left, y + text_offset(SMALL_PT, dpi),
                      L"Время: ", data->time_str);
    }

    draw_description(dc, data->description, dpi);

    DeleteObject(title);
    DeleteObject(header_text);
    DeleteObject(small);
    DeleteObject(phone);
    DeleteObject(info_bold);
    DeleteObject(info);
    RestoreDC(dc, -1);
}

int label_load_fonts(HINSTANCE inst) {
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
        wstr_copy(g_label_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }

    regular_handle = LoadResource(inst, regular_info);
    bold_handle = LoadResource(inst, bold_info);
    regular = LockResource(regular_handle);
    bold = LockResource(bold_handle);
    regular_size = SizeofResource(inst, regular_info);
    bold_size = SizeofResource(inst, bold_info);
    if (regular == NULL || bold == NULL || regular_size == 0 || bold_size == 0) {
        wstr_copy(g_label_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }

    /* Ресурсы живут в образе exe, буфер валиден всё время работы. */
    if (AddFontMemResourceEx(regular, regular_size, NULL, &loaded) == NULL ||
        AddFontMemResourceEx(bold, bold_size, NULL, &loaded) == NULL) {
        wstr_copy(g_label_font_family, LF_FACESIZE, L"Consolas");
        return 0;
    }

    return 1;
}
