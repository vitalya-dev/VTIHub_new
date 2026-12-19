/* Этикетка 57x40 мм: отрисовка через GDI.
 *
 * Геометрия и кегли перенесены из vtihub/label.py один в один, чтобы
 * напечатанная этикетка совпадала с текущей PDF-версией. */
#pragma once

#include <windows.h>

typedef struct {
    const wchar_t *phone;
    const wchar_t *client_name;
    /* Подпись второй строки: NULL — «Клиент: » (окно labeler), бот передаёт
     * «Принял(а): », как в PDF-этикетке. */
    const wchar_t *client_prefix;
    const wchar_t *time_str;
    const wchar_t *description;
} LabelData;

/* Семейство шрифта этикетки. По умолчанию Terminus из ресурсов exe. */
extern wchar_t g_label_font_family[LF_FACESIZE];

/* Загружает Terminus TTF из ресурсов (id 1 и 2). При неудаче — Consolas.
 * Возвращает 1, если встроенный шрифт поднялся. */
int label_load_fonts(HINSTANCE inst);

/* Рисует этикетку на весь лист в HDC с указанным DPI. */
void label_draw(HDC dc, const LabelData *data, int dpi);
