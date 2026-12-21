/* Мелкие строковые утилиты: в mingw-w64 безопасные функции CRT есть,
 * но ведут себя по-разному, поэтому обходимся своими. */
#pragma once

#include <wchar.h>
#include <stddef.h>
#include <windows.h>

static inline void wstr_copy(wchar_t *dst, size_t cch, const wchar_t *src) {
    size_t i = 0;
    if (dst == NULL || cch == 0) {
        return;
    }
    for (; i + 1 < cch && src != NULL && src[i] != L'\0'; i++) {
        dst[i] = src[i];
    }
    dst[i] = L'\0';
}

static inline void wstr_trim(wchar_t *s) {
    wchar_t *start = s;
    size_t len;

    if (s == NULL) {
        return;
    }
    while (*start == L' ' || *start == L'\t' || *start == L'\r' || *start == L'\n') {
        start++;
    }
    if (start != s) {
        size_t i = 0;
        while (start[i] != L'\0') {
            s[i] = start[i];
            i++;
        }
        s[i] = L'\0';
    }

    len = wcslen(s);
    while (len > 0) {
        wchar_t c = s[len - 1];
        if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') {
            break;
        }
        s[--len] = L'\0';
    }
}

/* Убирает \r, которые Windows добавляет к строкам в многострочном EDIT. */
static inline void wstr_strip_cr(wchar_t *s) {
    size_t i = 0;
    size_t j = 0;

    if (s == NULL) {
        return;
    }
    while (s[i] != L'\0') {
        if (s[i] != L'\r') {
            s[j++] = s[i];
        }
        i++;
    }
    s[j] = L'\0';
}
