#include "printer.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "util.h"

static void set_error(wchar_t *err, int cch, const wchar_t *format, ...) {
    va_list args;

    if (err == NULL || cch <= 0) {
        return;
    }
    va_start(args, format);
    _vsnwprintf(err, (size_t)cch, format, args);
    va_end(args);
    err[cch - 1] = L'\0';
}

int printer_default(wchar_t *out, int cch) {
    DWORD size;

    if (out == NULL || cch <= 0) {
        return 0;
    }
    out[0] = L'\0';
    size = (DWORD)cch;
    if (!GetDefaultPrinterW(out, &size)) {
        out[0] = L'\0';
        return 0;
    }
    return 1;
}

int printer_list(wchar_t *names, int max_names, int cch_each) {
    DWORD needed = 0;
    DWORD returned = 0;
    BYTE *buffer;
    PRINTER_INFO_4W *info;
    int count = 0;

    if (names == NULL || max_names <= 0 || cch_each <= 0) {
        return 0;
    }

    EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, 4, NULL, 0, &needed, &returned);
    if (needed == 0) {
        return 0;
    }
    buffer = (BYTE *)malloc(needed);
    if (buffer == NULL) {
        return 0;
    }
    if (!EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, 4, buffer, needed, &needed, &returned)) {
        free(buffer);
        return 0;
    }

    info = (PRINTER_INFO_4W *)buffer;
    for (DWORD i = 0; i < returned && count < max_names; i++) {
        wstr_copy(names + (size_t)count * cch_each, (size_t)cch_each, info[i].pPrinterName);
        count++;
    }
    free(buffer);
    return count;
}

static int dots_to_01mm(int dots, int dpi) {
    return (int)lround((double)dots * 254.0 / (double)dpi);
}

int printer_print_receipt(const wchar_t *printer, const Receipt *r, const Config *cfg,
                          wchar_t *err, int err_cch) {
    HANDLE handle = NULL;
    DEVMODEW *devmode = NULL;
    LONG devmode_size;
    HDC ref_dc = NULL;
    HDC measure_dc = NULL;
    HDC dc = NULL;
    DOCINFOW doc;
    int dpi;
    int width;
    int height;
    int result = -1;
    int max_attempt;

    if (err != NULL && err_cch > 0) {
        err[0] = L'\0';
    }
    if (printer == NULL || printer[0] == L'\0') {
        set_error(err, err_cch, L"принтер не выбран");
        return -1;
    }
    if (r == NULL) {
        set_error(err, err_cch, L"нет данных акта");
        return -1;
    }

    if (!OpenPrinterW((LPWSTR)printer, &handle, NULL)) {
        set_error(err, err_cch, L"не удалось открыть принтер «%ls» (код %lu)", printer,
                  (unsigned long)GetLastError());
        return -1;
    }

    devmode_size = DocumentPropertiesW(NULL, handle, (LPWSTR)printer, NULL, NULL, 0);
    if (devmode_size <= 0) {
        set_error(err, err_cch, L"драйвер не отдал параметры печати (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }
    devmode = (DEVMODEW *)malloc((size_t)devmode_size);
    if (devmode == NULL) {
        set_error(err, err_cch, L"не хватило памяти под DEVMODE");
        goto cleanup;
    }
    if (DocumentPropertiesW(NULL, handle, (LPWSTR)printer, devmode, NULL, DM_OUT_BUFFER) < 0) {
        set_error(err, err_cch, L"не удалось прочитать DEVMODE (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }

    /* Референсный DC с текущими настройками драйвера: узнаём DPI и ширину
     * печатаемой области (у чекового принтера это вся ширина ленты). */
    ref_dc = CreateDCW(L"WINSPOOL", printer, NULL, devmode);
    if (ref_dc == NULL) {
        set_error(err, err_cch, L"не удалось создать контекст принтера (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }
    dpi = GetDeviceCaps(ref_dc, LOGPIXELSX);
    if (dpi <= 0) {
        dpi = 180;
    }
    width = GetDeviceCaps(ref_dc, HORZRES);
    if (width <= 0) {
        width = 512;
    }
    DeleteDC(ref_dc);
    ref_dc = NULL;

    measure_dc = CreateCompatibleDC(NULL);
    if (measure_dc == NULL) {
        set_error(err, err_cch, L"не удалось создать контекст для расчёта вёрстки");
        goto cleanup;
    }
    height = receipt_layout(measure_dc, r, cfg, dpi, width, FALSE);
    DeleteDC(measure_dc);
    measure_dc = NULL;
    if (height <= 0) {
        set_error(err, err_cch, L"не удалось рассчитать высоту чека");
        goto cleanup;
    }

    devmode->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION |
                         DM_SCALE;
    devmode->dmPaperSize = DMPAPER_USER;
    devmode->dmPaperWidth = (short)dots_to_01mm(width, dpi);
    devmode->dmOrientation = DMORIENT_PORTRAIT;
    devmode->dmScale = 100;

    /* Высота страницы = высота чека + запас 3 мм на погрешность драйвера. */
    for (max_attempt = 0; max_attempt < 2; max_attempt++) {
        int paper_height = height + (int)lround(3.0 * dpi / 25.4);

        devmode->dmPaperLength = (short)dots_to_01mm(paper_height, dpi);
        if (DocumentPropertiesW(NULL, handle, (LPWSTR)printer, devmode, devmode,
                                DM_IN_BUFFER | DM_OUT_BUFFER) < 0) {
            set_error(err, err_cch, L"драйвер отклонил свою бумагу (код %lu)",
                      (unsigned long)GetLastError());
            goto cleanup;
        }

        dc = CreateDCW(L"WINSPOOL", printer, NULL, devmode);
        if (dc == NULL) {
            set_error(err, err_cch, L"не удалось создать контекст принтера (код %lu)",
                      (unsigned long)GetLastError());
            goto cleanup;
        }

        {
            int real_w = GetDeviceCaps(dc, HORZRES);
            int real_h = GetDeviceCaps(dc, VERTRES);

            if (real_w > 0 && real_w != width) {
                width = real_w;
                measure_dc = CreateCompatibleDC(NULL);
                if (measure_dc != NULL) {
                    height = receipt_layout(measure_dc, r, cfg, dpi, width, FALSE);
                    DeleteDC(measure_dc);
                    measure_dc = NULL;
                }
            }
            if (real_h >= height || max_attempt == 1) {
                break;
            }
            DeleteDC(dc);
            dc = NULL;
            height += (height - real_h) + (int)lround(2.0 * dpi / 25.4);
        }
    }
    if (dc == NULL) {
        set_error(err, err_cch, L"не удалось создать контекст принтера");
        goto cleanup;
    }

    ZeroMemory(&doc, sizeof(doc));
    doc.cbSize = sizeof(doc);
    doc.lpszDocName = L"Акт выполненных работ";

    if (StartDocW(dc, &doc) <= 0) {
        set_error(err, err_cch, L"принтер не принял задание (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }
    if (StartPage(dc) <= 0) {
        set_error(err, err_cch, L"ошибка StartPage (код %lu)", (unsigned long)GetLastError());
        AbortDoc(dc);
        goto cleanup;
    }
    receipt_layout(dc, r, cfg, dpi, width, TRUE);
    if (EndPage(dc) <= 0) {
        set_error(err, err_cch, L"ошибка EndPage (код %lu)", (unsigned long)GetLastError());
        AbortDoc(dc);
        goto cleanup;
    }
    if (EndDoc(dc) <= 0) {
        set_error(err, err_cch, L"ошибка EndDoc (код %lu)", (unsigned long)GetLastError());
        goto cleanup;
    }
    result = 0;

cleanup:
    if (measure_dc != NULL) {
        DeleteDC(measure_dc);
    }
    if (ref_dc != NULL) {
        DeleteDC(ref_dc);
    }
    if (dc != NULL) {
        DeleteDC(dc);
    }
    if (devmode != NULL) {
        free(devmode);
    }
    if (handle != NULL) {
        ClosePrinter(handle);
    }
    return result;
}
