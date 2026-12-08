#include "preview.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "util.h"

#define LABEL_W_MM 57.0
#define LABEL_H_MM 40.0

static int write_all(HANDLE file, const void *data, DWORD size) {
    DWORD written = 0;

    return WriteFile(file, data, size, &written, NULL) && written == size;
}

int preview_bmp(const wchar_t *path, const LabelData *data, int dpi) {
    int width;
    int height;
    int row_size;
    int image_size;
    BITMAPINFO bmi;
    HDC memory;
    HBITMAP bitmap;
    HGDIOBJ old;
    void *bits = NULL;
    BITMAPFILEHEADER file_header;
    BITMAPINFOHEADER info_header;
    HANDLE file = INVALID_HANDLE_VALUE;
    int result = -1;

    if (path == NULL || data == NULL) {
        return -1;
    }
    if (dpi <= 0) {
        dpi = 203;
    }

    width = (int)(LABEL_W_MM * dpi / 25.4 + 0.5);
    height = (int)(LABEL_H_MM * dpi / 25.4 + 0.5);
    row_size = ((width * 3 + 3) / 4) * 4;
    image_size = row_size * height;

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
        DeleteDC(memory);
        return -1;
    }
    old = SelectObject(memory, bitmap);

    label_draw(memory, data, dpi);
    GdiFlush();

    ZeroMemory(&file_header, sizeof(file_header));
    file_header.bfType = 0x4D42; /* "BM" */
    file_header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    file_header.bfSize = file_header.bfOffBits + (DWORD)image_size;

    info_header = bmi.bmiHeader;
    info_header.biSizeImage = (DWORD)image_size;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        goto cleanup;
    }
    if (!write_all(file, &file_header, sizeof(file_header)) ||
        !write_all(file, &info_header, sizeof(info_header)) ||
        !write_all(file, bits, (DWORD)image_size)) {
        goto cleanup;
    }
    result = 0;

cleanup:
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    return result;
}
