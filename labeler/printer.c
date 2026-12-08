#include "printer.h"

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

int printer_print(const wchar_t *printer, const LabelData *data, int copies,
                  wchar_t *err, int err_cch) {
    HANDLE handle = NULL;
    DEVMODEW *devmode = NULL;
    HDC dc = NULL;
    LONG devmode_size;
    DOCINFOW doc;
    int dpi;
    int result = -1;

    if (err != NULL && err_cch > 0) {
        err[0] = L'\0';
    }
    if (printer == NULL || printer[0] == L'\0') {
        set_error(err, err_cch, L"принтер не выбран");
        return -1;
    }
    if (copies < 1) {
        copies = 1;
    }

    if (!OpenPrinterW((LPWSTR)printer, &handle, NULL)) {
        set_error(err, err_cch, L"не удалось открыть принтер «%ls» (код %lu)", printer,
                  (unsigned long)GetLastError());
        return -1;
    }

    /* Своя бумага 57x40 мм: DMPAPER_USER + размеры в 0.1 мм. */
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

    devmode->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION |
                         DM_SCALE;
    devmode->dmPaperSize = DMPAPER_USER;
    devmode->dmPaperWidth = 570;
    devmode->dmPaperLength = 400;
    devmode->dmOrientation = DMORIENT_PORTRAIT;
    devmode->dmScale = 100;

    if (DocumentPropertiesW(NULL, handle, (LPWSTR)printer, devmode, devmode,
                            DM_IN_BUFFER | DM_OUT_BUFFER) < 0) {
        set_error(err, err_cch, L"драйвер отклонил бумагу 57x40 мм (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }

    dc = CreateDCW(L"WINSPOOL", printer, NULL, devmode);
    if (dc == NULL) {
        set_error(err, err_cch, L"не удалось создать контекст принтера (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }

    dpi = GetDeviceCaps(dc, LOGPIXELSX);
    if (dpi <= 0) {
        dpi = 203;
    }

    ZeroMemory(&doc, sizeof(doc));
    doc.cbSize = sizeof(doc);
    doc.lpszDocName = L"Этикетка VTIHub";

    if (StartDocW(dc, &doc) <= 0) {
        set_error(err, err_cch, L"принтер не принял задание (код %lu)",
                  (unsigned long)GetLastError());
        goto cleanup;
    }

    for (int copy = 0; copy < copies; copy++) {
        if (StartPage(dc) <= 0) {
            set_error(err, err_cch, L"ошибка StartPage (код %lu)",
                      (unsigned long)GetLastError());
            AbortDoc(dc);
            goto cleanup;
        }
        label_draw(dc, data, dpi);
        if (EndPage(dc) <= 0) {
            set_error(err, err_cch, L"ошибка EndPage (код %lu)",
                      (unsigned long)GetLastError());
            AbortDoc(dc);
            goto cleanup;
        }
    }

    if (EndDoc(dc) <= 0) {
        set_error(err, err_cch, L"ошибка EndDoc (код %lu)", (unsigned long)GetLastError());
        goto cleanup;
    }

    result = 0;

cleanup:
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
