#include "phone.h"

#include <wchar.h>
#include <wctype.h>

#include "util.h"

static int is_digit(wchar_t c) {
    return c >= L'0' && c <= L'9';
}

/* Копирует только цифры и '+', как re.sub(r"[^\d+]", "") в Python. */
static void keep_digits_and_plus(const wchar_t *src, wchar_t *out, size_t cch) {
    size_t j = 0;
    for (size_t i = 0; src != NULL && src[i] != L'\0' && j + 1 < cch; i++) {
        if (is_digit(src[i]) || src[i] == L'+') {
            out[j++] = src[i];
        }
    }
    out[j] = L'\0';
}

int phone_is_valid(const wchar_t *raw) {
    wchar_t buf[128];
    size_t len;

    if (raw == NULL) {
        return 0;
    }
    wstr_copy(buf, sizeof(buf) / sizeof(buf[0]), raw);
    wstr_trim(buf);
    len = wcslen(buf);

    if (len == 11 && buf[0] == L'8') {
        for (size_t i = 1; i < len; i++) {
            if (!is_digit(buf[i])) {
                return 0;
            }
        }
        return 1;
    }

    if (len == 12 && buf[0] == L'+' && buf[1] == L'7') {
        for (size_t i = 2; i < len; i++) {
            if (!is_digit(buf[i])) {
                return 0;
            }
        }
        return 1;
    }

    return 0;
}

void phone_format(const wchar_t *raw, wchar_t *out, size_t cch) {
    wchar_t cleaned[128];
    size_t len;

    if (out == NULL || cch == 0) {
        return;
    }
    if (raw == NULL) {
        out[0] = L'\0';
        return;
    }

    keep_digits_and_plus(raw, cleaned, sizeof(cleaned) / sizeof(cleaned[0]));
    len = wcslen(cleaned);

    if (len == 12 && cleaned[0] == L'+' && cleaned[1] == L'7') {
        _snwprintf(out, cch, L"+7 (%ls) %ls-%ls-%ls",
                   (wchar_t[4]){cleaned[2], cleaned[3], cleaned[4], L'\0'},
                   (wchar_t[4]){cleaned[5], cleaned[6], cleaned[7], L'\0'},
                   (wchar_t[3]){cleaned[8], cleaned[9], L'\0'},
                   (wchar_t[3]){cleaned[10], cleaned[11], L'\0'});
        out[cch - 1] = L'\0';
        return;
    }

    if (len == 11 && cleaned[0] == L'8') {
        _snwprintf(out, cch, L"8 (%ls) %ls-%ls-%ls",
                   (wchar_t[4]){cleaned[1], cleaned[2], cleaned[3], L'\0'},
                   (wchar_t[4]){cleaned[4], cleaned[5], cleaned[6], L'\0'},
                   (wchar_t[3]){cleaned[7], cleaned[8], L'\0'},
                   (wchar_t[3]){cleaned[9], cleaned[10], L'\0'});
        out[cch - 1] = L'\0';
        return;
    }

    wstr_copy(out, cch, raw);
}

void phone_qr_text(const wchar_t *phone, wchar_t *out, size_t cch) {
    keep_digits_and_plus(phone, out, cch);
}
