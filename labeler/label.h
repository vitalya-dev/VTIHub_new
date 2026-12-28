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

/* Рисует этикетку на весь лист в HDC с указанным DPI.
 * Шрифт — системный Consolas, как в PDF-версии (vtihub/label.py). */
void label_draw(HDC dc, const LabelData *data, int dpi);
