/* Телефон: валидация, форматирование и содержимое QR — порт
 * web/offline.js и vtihub/formatting.py. */
#pragma once

#include <wchar.h>
#include <stddef.h>

/* Тот же контракт, что в offline.js: 8XXXXXXXXXX или +7XXXXXXXXXX. */
int phone_is_valid(const wchar_t *raw);

/* "+71234567890" -> "+7 (123) 456-78-90", "81234567890" -> "8 (123) 456-78-90". */
void phone_format(const wchar_t *raw, wchar_t *out, size_t cch);

/* Содержимое QR: только цифры и '+', как в label.py. */
void phone_qr_text(const wchar_t *phone, wchar_t *out, size_t cch);
