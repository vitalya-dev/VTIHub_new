#include "tspl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Та же геометрия, что в label.c/preview.c (57x40 мм). */
#define LABEL_W_MM 57.0
#define LABEL_H_MM 40.0

static int write_all(HANDLE file, const void *data, DWORD size) {
    DWORD written = 0;

    return WriteFile(file, data, size, &written, NULL) && written == size;
}

int tspl_write(const wchar_t *path, const LabelData *data, int dpi, int copies) {
    BITMAPINFO bmi;
    HDC memory = NULL;
    HBITMAP bitmap = NULL;
    HGDIOBJ old = NULL;
    void *bits = NULL;
    unsigned char *row = NULL;
    int width;
    int height;
    int row_size;
    int width_bytes;
    int x;
    int y;
    char header[256];
    char footer[64];
    int header_len;
    int footer_len;
    HANDLE file = INVALID_HANDLE_VALUE;
    int result = -1;

    if (path == NULL || path[0] == L'\0' || data == NULL) {
        return -1;
    }
    if (dpi <= 0) {
        dpi = 203;
    }
    if (copies < 1) {
        copies = 1;
    }

    width = (int)(LABEL_W_MM * dpi / 25.4 + 0.5);
    height = (int)(LABEL_H_MM * dpi / 25.4 + 0.5);
    width_bytes = (width + 7) / 8;
    row_size = ((width * 3 + 3) / 4) * 4;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = height; /* bottom-up, как в обычном BMP */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;

    memory = CreateCompatibleDC(NULL);
    if (memory == NULL) {
        return -1;
    }
    bitmap = CreateDIBSection(memory, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bitmap == NULL || bits == NULL) {
        goto cleanup;
    }
    old = SelectObject(memory, bitmap);
    label_draw(memory, data, dpi);
    GdiFlush();

    row = (unsigned char *)calloc(1, (size_t)width_bytes);
    if (row == NULL) {
        goto cleanup;
    }

    header_len = _snprintf(header, sizeof(header),
                           "SIZE %d mm,%d mm\r\n"
                           "GAP 2 mm,0 mm\r\n"
                           "DIRECTION 0\r\n"
                           "REFERENCE 0,0\r\n"
                           "SPEED 4\r\n"
                           "DENSITY 8\r\n"
                           "CLS\r\n"
                           "BITMAP 0,0,%d,%d,0,",
                           (int)(LABEL_W_MM + 0.5), (int)(LABEL_H_MM + 0.5), width_bytes,
                           height);
    footer_len = _snprintf(footer, sizeof(footer), "\r\nPRINT %d,1\r\n", copies);
    if (header_len <= 0 || footer_len <= 0) {
        goto cleanup;
    }

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (file == INVALID_HANDLE_VALUE) {
        goto cleanup;
    }
    if (!write_all(file, header, (DWORD)header_len)) {
        goto cleanup;
    }

    /* DIB в памяти bottom-up, в TSPL строки идут сверху вниз. */
    for (y = 0; y < height; y++) {
        const unsigned char *src =
            (const unsigned char *)bits + (size_t)(height - 1 - y) * (size_t)row_size;

        memset(row, 0, (size_t)width_bytes);
        for (x = 0; x < width; x++) {
            int b = src[x * 3];
            int g = src[x * 3 + 1];
            int r = src[x * 3 + 2];
            int gray = (r * 30 + g * 59 + b * 11) / 100;

            /* 2120TL трактует 0 как чёрную точку, 1 — как белую
             * (проверено печатью: без инверсии фон выходил чёрным). */
            if (gray >= 128) {
                row[x >> 3] |= (unsigned char)(0x80u >> (x & 7));
            }
        }
        if (!write_all(file, row, (DWORD)width_bytes)) {
            goto cleanup;
        }
    }

    if (!write_all(file, footer, (DWORD)footer_len)) {
        goto cleanup;
    }
    result = 0;

cleanup:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    free(row);
    if (memory != NULL) {
        if (old != NULL) {
            SelectObject(memory, old);
        }
        if (bitmap != NULL) {
            DeleteObject(bitmap);
        }
        DeleteDC(memory);
    }
    return result;
}
