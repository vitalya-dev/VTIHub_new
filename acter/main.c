#include <windows.h>

#include <process.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "app.h"
#include "config.h"
#include "preview.h"
#include "printer.h"
#include "receipt.h"
#include "util.h"

#define WINDOW_CLASS L"VTIHubAct"
#define WINDOW_TITLE L"Печать актов — VTIHub"
#define APP_ICON_ID 1
#define MAX_PRINTERS 64
#define PRINTER_NAME_MAX 256
#define ITEMS_MAX 8192

#define HOTKEY_ID 1
#define WM_APP_TRAY (WM_APP + 2)
#define WM_APP_SHOW (WM_APP + 3)
#define IDM_TRAY_SHOW 2001
#define IDM_TRAY_EXIT 2002

#define AUTOSTART_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define AUTOSTART_NAME L"VTIHubAct"

static BOOL g_start_hidden;
static BOOL g_tray_added;
static NOTIFYICONDATAW g_tray;
static UINT g_taskbar_created;

static HICON load_app_icon(HINSTANCE inst, int width, int height);

App g_app;

static wchar_t g_last_error[512];

static const wchar_t *DEMO_ITEMS =
    L"Установка ПО | 1 | 1250\n"
    L"Материнская плата Asus B150 | 1 | 7200\n"
    L"Термопаста КПТ-8 | 2 | 350";

typedef struct {
    wchar_t preview[MAX_PATH];
    wchar_t printer[PRINTER_NAME_MAX];
    wchar_t config[MAX_PATH];
    wchar_t number[32];
    wchar_t date[64];
    wchar_t items[ITEMS_MAX];
    int print;
    int print_test;
    int list_printers;
    int help;
    int dpi;
    int hidden;
    int install_autostart;
    int remove_autostart;
} Args;

typedef struct {
    wchar_t printer[PRINTER_NAME_MAX];
    Receipt receipt;
    Config cfg;
} PrintJob;

/* ---------- консоль для CLI-режима ---------- */

static void console_attach(void) {
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);

    if (handle != NULL && handle != INVALID_HANDLE_VALUE) {
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        AllocConsole();
    }
}

static void console_write(const wchar_t *text) {
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;

    if (handle != NULL && handle != INVALID_HANDLE_VALUE &&
        WriteConsoleW(handle, text, (DWORD)wcslen(text), &written, NULL)) {
        return;
    }
    {
        char buffer[16384];
        int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer, sizeof(buffer), NULL, NULL);

        if (size > 1) {
            WriteFile(handle, buffer, (DWORD)(size - 1), &written, NULL);
        }
    }
}

static void console_line(const wchar_t *text) {
    console_write(text);
    console_write(L"\n");
}

static void print_help(void) {
    console_line(L"Печать актов выполненных работ (чек 80 мм) — VTIHub");
    console_line(L"");
    console_line(L"  acter.exe                          открыть окно");
    console_line(L"  acter.exe --print-test             тестовый акт на принтер из конфига");
    console_line(L"  acter.exe --list-printers          список локальных принтеров");
    console_line(L"  acter.exe --preview файл.bmp       отрисовать чек в BMP без принтера");
    console_line(L"  acter.exe --print --date \"21.12.2026 15:30\" --item \"Установка ПО | 1250\" ...");
    console_line(L"                                     сразу напечатать акт (без окна)");
    console_line(L"  acter.exe --number 483917          номер акта (6 цифр; без него — случайный)");
    console_line(L"  acter.exe --printer \"Имя\"          выбрать принтер (локальное имя)");
    console_line(L"  acter.exe --config путь.ini        другой файл настроек");
    console_line(L"  acter.exe --dpi 180                DPI для --preview (по умолчанию 180)");
    console_line(L"  acter.exe --hidden                 запустить свёрнутым в трей");
    console_line(L"  acter.exe --install-autostart      прописать автозагрузку с --hidden");
    console_line(L"  acter.exe --remove-autostart       убрать автозагрузку");
    console_line(L"");
    console_line(L"Позиции: «Название | Кол-во | Цена» или «Название - Цена» (для CLI).");
    console_line(L"Настройки — acter.ini рядом с exe: [printer] name, [hotkey] combo,");
    console_line(L"[receipt] company/address/phone/footer.");
    console_line(L"В окне: Tab/Shift+Tab — переход по полям; Enter: Название → Кол-во → Цена");
    console_line(L"→ добавить; F2/двойной клик — изменить, Delete — удалить; Ctrl+Enter/F5 — печать.");
}

/* ---------- аргументы ---------- */

static void append_item(Args *args, const wchar_t *value) {
    size_t cur = wcslen(args->items);
    size_t add = wcslen(value);

    if (cur > 0) {
        if (cur + 1 >= ITEMS_MAX) {
            return;
        }
        args->items[cur++] = L'\n';
        args->items[cur] = L'\0';
    }
    if (cur + add >= ITEMS_MAX) {
        add = ITEMS_MAX - 1 - cur;
    }
    wcsncpy(args->items + cur, value, add);
    args->items[cur + add] = L'\0';
}

static void parse_args(Args *args) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    ZeroMemory(args, sizeof(*args));
    args->dpi = 180;
    if (argv == NULL) {
        return;
    }

    for (int i = 1; i < argc; i++) {
        const wchar_t *arg = argv[i];

        if (wcscmp(arg, L"--help") == 0 || wcscmp(arg, L"-h") == 0) {
            args->help = 1;
        } else if (wcscmp(arg, L"--print-test") == 0) {
            args->print_test = 1;
        } else if (wcscmp(arg, L"--print") == 0) {
            args->print = 1;
        } else if (wcscmp(arg, L"--list-printers") == 0) {
            args->list_printers = 1;
        } else if (wcscmp(arg, L"--preview") == 0 && i + 1 < argc) {
            wstr_copy(args->preview, MAX_PATH, argv[++i]);
        } else if (wcscmp(arg, L"--printer") == 0 && i + 1 < argc) {
            wstr_copy(args->printer, PRINTER_NAME_MAX, argv[++i]);
        } else if (wcscmp(arg, L"--config") == 0 && i + 1 < argc) {
            wstr_copy(args->config, MAX_PATH, argv[++i]);
        } else if (wcscmp(arg, L"--date") == 0 && i + 1 < argc) {
            wstr_copy(args->date, 64, argv[++i]);
        } else if ((wcscmp(arg, L"--item") == 0 || wcscmp(arg, L"--items") == 0) &&
                   i + 1 < argc) {
            append_item(args, argv[++i]);
        } else if (wcscmp(arg, L"--hidden") == 0) {
            args->hidden = 1;
        } else if (wcscmp(arg, L"--install-autostart") == 0) {
            args->install_autostart = 1;
        } else if (wcscmp(arg, L"--remove-autostart") == 0) {
            args->remove_autostart = 1;
        } else if (wcscmp(arg, L"--dpi") == 0 && i + 1 < argc) {
            int dpi = _wtoi(argv[++i]);

            if (dpi >= 96 && dpi <= 1200) {
                args->dpi = dpi;
            }
        }
    }
    LocalFree(argv);
}

/* ---------- данные акта ---------- */

static void now_date(wchar_t *out, int cch) {
    SYSTEMTIME st;

    GetLocalTime(&st);
    _snwprintf(out, (size_t)cch, L"%02d.%02d.%04d %02d:%02d", st.wDay, st.wMonth, st.wYear,
               st.wHour, st.wMinute);
    out[cch - 1] = L'\0';
}

static void update_date_label(void) {
    wchar_t date[64];
    wchar_t text[128];

    now_date(date, 64);
    _snwprintf(text, 128, L"Дата: %ls", date);
    text[127] = L'\0';
    SetWindowTextW(g_app.h_date, text);
}

/* ---------- заполнение данных акта ---------- */

static int fill_receipt(const Args *args, Receipt *r, int demo_defaults, wchar_t *err,
                        int err_cch) {
    wchar_t items_text[ITEMS_MAX];
    const wchar_t *date = args->date;

    ZeroMemory(r, sizeof(*r));
    if (date[0] != L'\0') {
        wstr_copy(r->date, 64, date);
    } else {
        now_date(r->date, 64);
    }
    wstr_trim(r->date);

    if (args->items[0] != L'\0') {
        wstr_copy(items_text, ITEMS_MAX, args->items);
    } else if (demo_defaults) {
        wstr_copy(items_text, ITEMS_MAX, DEMO_ITEMS);
    } else {
        items_text[0] = L'\0';
    }
    if (!receipt_parse_items(items_text, r->items, RECEIPT_MAX_ITEMS, &r->item_count,
                             &r->total_kop, err, err_cch)) {
        return 0;
    }
    return 1;
}

/* ---------- печать ---------- */

static int resolve_printer(wchar_t *out, int cch) {
    if (out == NULL || cch <= 0) {
        return 0;
    }
    if (g_app.cfg.printer[0] != L'\0') {
        wstr_copy(out, (size_t)cch, g_app.cfg.printer);
        return 1;
    }
    return printer_default(out, cch);
}

static unsigned __stdcall print_worker(void *param) {
    PrintJob *job = (PrintJob *)param;
    wchar_t error[512];
    int result;

    error[0] = L'\0';
    result = printer_print_receipt(job->printer, &job->receipt, &job->cfg, error, 512);
    if (result == 0) {
        g_last_error[0] = L'\0';
    } else {
        wstr_copy(g_last_error, 512, error);
    }
    PostMessage(g_app.hwnd, WM_APP_PRINT_DONE, (WPARAM)(result == 0), 0);
    free(job);
    return 0;
}

static void start_print(void) {
    wchar_t date[64];
    wchar_t printer[PRINTER_NAME_MAX];
    Receipt tmp;
    PrintJob *job;

    now_date(date, 64);
    if (!ui_get_items(tmp.items, &tmp.item_count, &tmp.total_kop)) {
        ui_set_status(L"Добавьте хотя бы одну позицию", STATUS_KIND_ERROR);
        SetFocus(g_app.h_name);
        return;
    }
    if (!resolve_printer(printer, PRINTER_NAME_MAX)) {
        ui_set_status(L"Принтер не задан: [printer] name в acter.ini", STATUS_KIND_ERROR);
        return;
    }

    job = (PrintJob *)calloc(1, sizeof(*job));
    if (job == NULL) {
        ui_set_status(L"Не хватило памяти", STATUS_KIND_ERROR);
        return;
    }
    wstr_copy(job->printer, PRINTER_NAME_MAX, printer);
    job->cfg = g_app.cfg;
    wstr_copy(job->receipt.date, 64, date);
    job->receipt.item_count = tmp.item_count;
    job->receipt.total_kop = tmp.total_kop;
    for (int i = 0; i < tmp.item_count; i++) {
        job->receipt.items[i] = tmp.items[i];
    }

    ui_set_busy(TRUE);
    ui_set_status(L"Печать...", STATUS_KIND_PENDING);

    {
        HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, print_worker, job, 0, NULL);

        if (thread == NULL) {
            free(job);
            ui_set_busy(FALSE);
            ui_set_status(L"Не удалось запустить печать", STATUS_KIND_ERROR);
            return;
        }
        CloseHandle(thread);
    }
}

/* ---------- глобальная горячая клавиша ---------- */

static UINT key_from_name(const wchar_t *name) {
    if (name == NULL || name[0] == L'\0') {
        return 0;
    }
    if (name[1] == L'\0') {
        wchar_t c = name[0];

        if (c == L'`' || c == L'~') {
            return VK_OEM_3;
        }
        if (c >= L'a' && c <= L'z') {
            c = (wchar_t)(c - L'a' + L'A');
        }
        if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) {
            return (UINT)c;
        }
        return 0;
    }
    if (name[0] == L'F' || name[0] == L'f') {
        int number = _wtoi(name + 1);

        if (number >= 1 && number <= 24) {
            return (UINT)(VK_F1 + number - 1);
        }
    }
    if (_wcsicmp(name, L"space") == 0) {
        return VK_SPACE;
    }
    return 0;
}

static int parse_hotkey(const wchar_t *text, UINT *mods, UINT *vk) {
    wchar_t buffer[64];
    wchar_t *context = NULL;
    wchar_t *token;
    UINT m = 0;
    UINT key = 0;

    if (text == NULL || mods == NULL || vk == NULL) {
        return 0;
    }
    wstr_copy(buffer, 64, text);
    wstr_trim(buffer);
    if (buffer[0] == L'\0' || _wcsicmp(buffer, L"none") == 0) {
        return 0;
    }

    token = wcstok(buffer, L"+", &context);
    while (token != NULL) {
        wstr_trim(token);
        if (_wcsicmp(token, L"win") == 0) {
            m |= MOD_WIN;
        } else if (_wcsicmp(token, L"ctrl") == 0) {
            m |= MOD_CONTROL;
        } else if (_wcsicmp(token, L"alt") == 0) {
            m |= MOD_ALT;
        } else if (_wcsicmp(token, L"shift") == 0) {
            m |= MOD_SHIFT;
        } else {
            key = key_from_name(token);
        }
        token = wcstok(NULL, L"+", &context);
    }
    if (key == 0) {
        return 0;
    }
    *mods = m;
    *vk = key;
    return 1;
}

static void show_app_window(HWND hwnd) {
    BOOL was_visible = IsWindowVisible(hwnd);

    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    } else {
        ShowWindow(hwnd, SW_SHOW);
    }
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    if (!was_visible && g_app.h_name != NULL) {
        SetFocus(g_app.h_name);
        SendMessageW(g_app.h_name, EM_SETSEL, 0, -1);
    }
}

/* ---------- трей ---------- */

static HICON tray_icon(HINSTANCE inst) {
    return load_app_icon(inst, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
}

static void tray_add(HWND hwnd) {
    ZeroMemory(&g_tray, sizeof(g_tray));
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_APP_TRAY;
    g_tray.hIcon = tray_icon(g_app.inst);
    wstr_copy(g_tray.szTip, sizeof(g_tray.szTip) / sizeof(g_tray.szTip[0]), WINDOW_TITLE);
    g_tray_added = Shell_NotifyIconW(NIM_ADD, &g_tray);
}

static void tray_remove(void) {
    if (g_tray_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        g_tray_added = FALSE;
    }
}

static void hide_app_window(HWND hwnd) {
    if (!g_tray_added) {
        tray_add(hwnd);
    }
    ShowWindow(hwnd, SW_HIDE);
}

static void toggle_app_window(HWND hwnd) {
    if (IsWindowVisible(hwnd)) {
        hide_app_window(hwnd);
    } else {
        show_app_window(hwnd);
    }
}

static void tray_menu(HWND hwnd) {
    POINT pt;
    HMENU menu = CreatePopupMenu();

    if (menu == NULL) {
        return;
    }
    AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW, L"Показать");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"Выход");

    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
}

/* ---------- окно ---------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbar_created != 0 && msg == g_taskbar_created) {
        if (g_tray_added) {
            g_tray_added = FALSE;
            tray_add(hwnd);
        }
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        ui_init(hwnd);
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        if (id == IDM_TRAY_SHOW) {
            show_app_window(hwnd);
            return 0;
        }
        if (id == IDM_TRAY_EXIT) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDOK) {
            if (!g_app.busy) {
                start_print();
            }
            return 0;
        }
        if (id == IDC_PRINT_BTN && code == BN_CLICKED) {
            if (!g_app.busy) {
                start_print();
            }
            return 0;
        }
        break;
    }

    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == g_app.h_hint) {
            SetTextColor((HDC)wp, RGB(0x66, 0x66, 0x66));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        if ((HWND)lp == g_app.h_total || (HWND)lp == g_app.h_status) {
            COLORREF color = RGB(0x22, 0x22, 0x22);

            if ((HWND)lp == g_app.h_status) {
                switch (g_app.status_kind) {
                case STATUS_KIND_PENDING:
                    color = RGB(0x00, 0x50, 0xA0);
                    break;
                case STATUS_KIND_OK:
                    color = RGB(0x1E, 0x7B, 0x34);
                    break;
                case STATUS_KIND_ERROR:
                    color = RGB(0xB0, 0x00, 0x20);
                    break;
                default:
                    color = RGB(0x55, 0x55, 0x55);
                    break;
                }
            }
            SetTextColor((HDC)wp, color);
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;

    case WM_APP_PRINT_DONE:
        ui_set_busy(FALSE);
        if (wp != 0) {
            update_date_label();
            ui_set_status(L"Акт напечатан", STATUS_KIND_OK);
            SetFocus(g_app.h_name);
            SendMessageW(g_app.h_name, EM_SETSEL, 0, -1);
        } else {
            wchar_t text[600];

            _snwprintf(text, 600, L"Ошибка: %ls", g_last_error);
            text[599] = L'\0';
            ui_set_status(text, STATUS_KIND_ERROR);
        }
        return 0;

    case WM_HOTKEY:
        if (wp == HOTKEY_ID) {
            toggle_app_window(hwnd);
        }
        return 0;

    case WM_APP_SHOW:
        show_app_window(hwnd);
        return 0;

    case WM_APP_TRAY:
        if ((UINT)lp == WM_LBUTTONDBLCLK) {
            show_app_window(hwnd);
        } else if ((UINT)lp == WM_RBUTTONUP || (UINT)lp == WM_CONTEXTMENU) {
            tray_menu(hwnd);
        }
        return 0;

    case WM_CLOSE:
        if (g_start_hidden || g_tray_added) {
            hide_app_window(hwnd);
            return 0;
        }
        break;

    case WM_DESTROY:
        UnregisterHotKey(hwnd, HOTKEY_ID);
        tray_remove();
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HICON load_app_icon(HINSTANCE inst, int width, int height) {
    HICON icon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(APP_ICON_ID), IMAGE_ICON, width, height,
                                   LR_DEFAULTCOLOR);

    return icon != NULL ? icon : LoadIconW(NULL, IDI_APPLICATION);
}

static int run_gui(HINSTANCE inst, int show) {
    WNDCLASSEXW wc;
    HWND hwnd;
    MSG msg;
    RECT rect;
    HANDLE mutex;
    UINT mods = 0;
    UINT vk = 0;
    ACCEL accel[2] = {
        {FVIRTKEY | FCONTROL, VK_RETURN, IDOK},
        {FVIRTKEY, VK_F5, IDOK},
    };
    HACCEL hotkeys = CreateAcceleratorTableW(accel, 2);

    mutex = CreateMutexW(NULL, TRUE, L"Local\\VTIHubActInstance");
    if (mutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(WINDOW_CLASS, NULL);

        if (existing != NULL) {
            PostMessageW(existing, WM_APP_SHOW, 0, 0);
        }
        CloseHandle(mutex);
        if (hotkeys != NULL) {
            DestroyAcceleratorTable(hotkeys);
        }
        return 0;
    }

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = load_app_icon(inst, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    wc.hIconSm = load_app_icon(inst, GetSystemMetrics(SM_CXSMICON),
                               GetSystemMetrics(SM_CYSMICON));
    wc.lpszClassName = WINDOW_CLASS;
    if (!RegisterClassExW(&wc)) {
        return 1;
    }

    rect.left = 0;
    rect.top = 0;
    rect.right = ui_client_width();
    rect.bottom = ui_client_height();
    AdjustWindowRectEx(&rect, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);

    hwnd = CreateWindowExW(0, WINDOW_CLASS, WINDOW_TITLE,
                           WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                           rect.bottom - rect.top, NULL, NULL, inst, NULL);
    if (hwnd == NULL) {
        return 1;
    }

    /* Дата — метка, на чеке всегда текущее время. */
    {
        update_date_label();
        SetFocus(g_app.h_name);
        SendMessageW(g_app.h_name, EM_SETSEL, 0, -1);
    }

    {
        wchar_t printer[PRINTER_NAME_MAX];

        if (resolve_printer(printer, PRINTER_NAME_MAX)) {
            wchar_t text[PRINTER_NAME_MAX + 32];

            _snwprintf(text, PRINTER_NAME_MAX + 32, L"Готово. Принтер: «%ls»", printer);
            text[PRINTER_NAME_MAX + 31] = L'\0';
            ui_set_status(text, STATUS_KIND_IDLE);
        } else {
            ui_set_status(L"Принтер не задан: [printer] name в acter.ini", STATUS_KIND_ERROR);
        }
    }

    g_start_hidden = (show == SW_HIDE);
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (g_start_hidden) {
        tray_add(hwnd);
    }

    if (parse_hotkey(g_app.cfg.hotkey, &mods, &vk)) {
        if (!RegisterHotKey(hwnd, HOTKEY_ID, mods | MOD_NOREPEAT, vk)) {
            wchar_t text[600];

            _snwprintf(text, 600, L"Горячая клавиша %ls занята другой программой",
                       g_app.cfg.hotkey);
            text[599] = L'\0';
            ui_set_status(text, STATUS_KIND_ERROR);
        }
    }

    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
            (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
            HWND focus = GetFocus();

            if (focus == g_app.h_btn) {
                if (!g_app.busy) {
                    start_print();
                }
                continue;
            }
            if (ui_handle_enter()) {
                continue;
            }
        }
        if (hotkeys != NULL && TranslateAcceleratorW(hwnd, hotkeys, &msg) != 0) {
            continue;
        }
        if (!IsDialogMessageW(g_app.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (hotkeys != NULL) {
        DestroyAcceleratorTable(hotkeys);
    }
    if (mutex != NULL) {
        CloseHandle(mutex);
    }
    return 0;
}

/* ---------- автозагрузка ---------- */

static int autostart_set(int enable) {
    HKEY key;
    LONG rc;

    rc = RegOpenKeyExW(HKEY_CURRENT_USER, AUTOSTART_KEY, 0, KEY_SET_VALUE, &key);
    if (rc != ERROR_SUCCESS) {
        return 0;
    }
    if (enable) {
        wchar_t exe[MAX_PATH];
        wchar_t value[MAX_PATH + 32];

        GetModuleFileNameW(NULL, exe, MAX_PATH);
        exe[MAX_PATH - 1] = L'\0';
        _snwprintf(value, MAX_PATH + 32, L"\"%ls\" --hidden", exe);
        value[MAX_PATH + 31] = L'\0';
        rc = RegSetValueExW(key, AUTOSTART_NAME, 0, REG_SZ, (const BYTE *)value,
                            (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, AUTOSTART_NAME);
        if (rc == ERROR_FILE_NOT_FOUND) {
            rc = ERROR_SUCCESS;
        }
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

/* ---------- CLI ---------- */

static int run_cli(const Args *args) {
    int exit_code = 0;

    if (args->list_printers) {
        wchar_t names[MAX_PRINTERS * PRINTER_NAME_MAX];
        wchar_t default_printer[PRINTER_NAME_MAX];
        int count = printer_list(names, MAX_PRINTERS, PRINTER_NAME_MAX);
        int has_default = printer_default(default_printer, PRINTER_NAME_MAX);

        if (count == 0) {
            console_line(L"Локальные принтеры не найдены.");
        }
        for (int i = 0; i < count; i++) {
            const wchar_t *name = names + (size_t)i * PRINTER_NAME_MAX;
            wchar_t line[PRINTER_NAME_MAX + 16];

            _snwprintf(line, PRINTER_NAME_MAX + 16, L"%ls%ls", name,
                       (has_default && wcscmp(name, default_printer) == 0) ? L"  (по умолчанию)"
                                                                          : L"");
            line[PRINTER_NAME_MAX + 15] = L'\0';
            console_line(line);
        }
        return 0;
    }

    if (args->preview[0] != L'\0') {
        Receipt receipt;
        wchar_t err[256];

        if (!fill_receipt(args, &receipt, 1, err, 256)) {
            wchar_t line[400];

            _snwprintf(line, 400, L"Ошибка: %ls", err);
            line[399] = L'\0';
            console_line(line);
            return 1;
        }
        if (preview_bmp(args->preview, &receipt, &g_app.cfg, args->dpi) == 0) {
            wchar_t line[MAX_PATH + 64];

            _snwprintf(line, MAX_PATH + 64, L"OK: превью сохранено в %ls", args->preview);
            line[MAX_PATH + 63] = L'\0';
            console_line(line);
        } else {
            console_line(L"Ошибка: не удалось записать BMP");
            exit_code = 1;
        }
        if (!args->print_test && !args->print) {
            return exit_code;
        }
    }

    if (args->print_test || args->print) {
        Receipt receipt;
        wchar_t err[256];
        wchar_t printer[PRINTER_NAME_MAX];
        wchar_t print_err[512];
        int demo = args->print_test;

        if (!fill_receipt(args, &receipt, demo, err, 256)) {
            wchar_t line[400];

            _snwprintf(line, 400, L"Ошибка: %ls", err);
            line[399] = L'\0';
            console_line(line);
            return 1;
        }
        if (!resolve_printer(printer, PRINTER_NAME_MAX)) {
            console_line(L"Ошибка: принтер не задан в acter.ini и не найден по умолчанию");
            return 1;
        }
        if (printer_print_receipt(printer, &receipt, &g_app.cfg, print_err, 512) == 0) {
            wchar_t line[400];

            _snwprintf(line, 400, L"OK: %ls отправлен на «%ls»",
                       demo ? L"тестовый акт" : L"акт", printer);
            line[399] = L'\0';
            console_line(line);
        } else {
            wchar_t line[600];

            _snwprintf(line, 600, L"Ошибка печати: %ls", print_err);
            line[599] = L'\0';
            console_line(line);
            exit_code = 1;
        }
    }
    return exit_code;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE previous, PWSTR cmdline, int show) {
    Args args;

    (void)previous;
    (void)cmdline;

    {
        LARGE_INTEGER qpc;

        QueryPerformanceCounter(&qpc);
        srand((unsigned)(GetTickCount() ^ GetCurrentProcessId() ^ (unsigned)qpc.LowPart));
    }
    parse_args(&args);
    g_app.inst = inst;

    if (args.help) {
        console_attach();
        print_help();
        return 0;
    }

    if (args.config[0] != L'\0') {
        wstr_copy(g_app.cfg_path, MAX_PATH, args.config);
    } else {
        config_default_path(g_app.cfg_path, MAX_PATH);
    }
    config_load(&g_app.cfg, g_app.cfg_path);
    if (args.printer[0] != L'\0') {
        wstr_copy(g_app.cfg.printer, PRINTER_NAME_MAX, args.printer);
    }

    if (args.preview[0] != L'\0' || args.print || args.print_test || args.list_printers) {
        console_attach();
        return run_cli(&args);
    }

    if (args.install_autostart || args.remove_autostart) {
        int enable = args.install_autostart;

        console_attach();
        if (autostart_set(enable)) {
            console_line(enable ? L"Автозагрузка включена: acter.exe --hidden"
                                : L"Автозагрузка выключена");
        } else {
            console_line(L"Не удалось изменить автозагрузку");
        }
        return 0;
    }

    return run_gui(inst, args.hidden ? SW_HIDE : show);
}
