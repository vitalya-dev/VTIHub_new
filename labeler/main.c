#include <windows.h>

#include <process.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "app.h"
#include "label.h"
#include "phone.h"
#include "preview.h"
#include "printer.h"
#include "tspl.h"
#include "util.h"

#define WINDOW_CLASS L"VTIHubLabeler"
#define WINDOW_TITLE L"Печать этикеток — VTIHub"
#define APP_ICON_ID 1
#define MAX_PRINTERS 64
#define PRINTER_NAME_MAX 256

#define HOTKEY_ID 1
#define WM_APP_TRAY (WM_APP + 2)
#define WM_APP_SHOW (WM_APP + 3)
#define IDM_TRAY_SHOW 2001
#define IDM_TRAY_EXIT 2002

#define AUTOSTART_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define AUTOSTART_NAME L"VTIHubLabeler"

static BOOL g_start_hidden;
static BOOL g_tray_added;
static NOTIFYICONDATAW g_tray;
static UINT g_taskbar_created;

static HICON load_app_icon(HINSTANCE inst, int width, int height);

App g_app;

static wchar_t g_last_error[512];
static wchar_t g_last_ok[512];

static const wchar_t *DEMO_PHONE = L"+7 (999) 123-45-67";
static const wchar_t *DEMO_CLIENT = L"Иван Иванов";
static const wchar_t *DEMO_TIME = L"14:30 15.05.2024";
static const wchar_t *DEMO_DESCRIPTION =
    L"Ноутбук не включается. При нажатии на кнопку питания мигает индикатор 3 раза. "
    L"Клиент просит сохранить все данные с диска D:, особенно папку с фотографиями. "
    L"Также нужно почистить систему охлаждения и заменить термопасту.";

typedef struct {
    wchar_t preview[MAX_PATH];
    wchar_t printer[PRINTER_NAME_MAX];
    wchar_t config[MAX_PATH];
    wchar_t phone[64];
    wchar_t client[256];
    wchar_t model[256];
    wchar_t issue[1024];
    wchar_t acc[256];
    wchar_t tspl[MAX_PATH];
    wchar_t time_text[64];
    wchar_t description[2048];
    int copies;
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
    wchar_t phone[64];
    wchar_t client_name[256];
    wchar_t time_str[64];
    wchar_t description[2048];
    LabelData data;
    int copies;
} PrintJob;

/* ---------- консоль для CLI-режима ---------- */

static void console_attach(void) {
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);

    /* Если вывод уже перенаправлен в файл/пайп — консоль не нужна. */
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
    /* Вывод перенаправлен в файл — пишем UTF-8. */
    {
        char buffer[8192];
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
    console_line(L"Печать этикеток VTIHub 57x40 мм");
    console_line(L"");
    console_line(L"  labeler.exe                        открыть окно");
    console_line(L"  labeler.exe --print-test           тестовая этикетка на принтер по умолчанию");
    console_line(L"  labeler.exe --list-printers        список локальных принтеров");
    console_line(L"  labeler.exe --preview файл.bmp     отрисовать этикетку в BMP без принтера");
    console_line(L"  labeler.exe --printer \"Имя\"        выбрать принтер (локальное имя)");
    console_line(L"  labeler.exe --config путь.ini      другой файл настроек");
    console_line(L"  labeler.exe --phone 89991234567 --client \"Иван\" --model \"Lenovo\" --issue \"Не включается\"");
    console_line(L"  labeler.exe --accessories \"БП\"     комплектация для --preview/--print-test");
    console_line(L"  labeler.exe --tspl файл.prn --phone ... --client ... --time ... --description ... [--copies N]");
    console_line(L"                                     TSPL-задание для прямой печати ботом (без принтера)");
    console_line(L"  labeler.exe --dpi 203              DPI для --preview/--tspl (по умолчанию 203)");
    console_line(L"  labeler.exe --hidden               запустить свёрнутым в трей (для автозагрузки)");
    console_line(L"  labeler.exe --install-autostart    прописать автозагрузку с --hidden");
    console_line(L"  labeler.exe --remove-autostart     убрать автозагрузку");
    console_line(L"");
    console_line(L"Горячая клавиша — [hotkey] combo в labeler.ini (по умолчанию ` — показать/спрятать).");
    console_line(L"Принтер — [printer] name в labeler.ini; без него берётся принтер по умолчанию.");
    console_line(L"");
    console_line(L"В окне: Tab/Shift+Tab — переход по полям, Enter — печать этикетки,");
    console_line(L"Shift+Enter в «Неисправности» — перенос строки.");
}

/* ---------- аргументы ---------- */

static void parse_args(Args *args) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    ZeroMemory(args, sizeof(*args));
    args->dpi = 203;
    args->copies = 1;
    if (argv == NULL) {
        return;
    }

    for (int i = 1; i < argc; i++) {
        const wchar_t *arg = argv[i];

        if (wcscmp(arg, L"--help") == 0 || wcscmp(arg, L"-h") == 0) {
            args->help = 1;
        } else if (wcscmp(arg, L"--print-test") == 0) {
            args->print_test = 1;
        } else if (wcscmp(arg, L"--list-printers") == 0) {
            args->list_printers = 1;
        } else if (wcscmp(arg, L"--preview") == 0 && i + 1 < argc) {
            wstr_copy(args->preview, MAX_PATH, argv[++i]);
        } else if (wcscmp(arg, L"--printer") == 0 && i + 1 < argc) {
            wstr_copy(args->printer, PRINTER_NAME_MAX, argv[++i]);
        } else if (wcscmp(arg, L"--config") == 0 && i + 1 < argc) {
            wstr_copy(args->config, MAX_PATH, argv[++i]);
        } else if (wcscmp(arg, L"--phone") == 0 && i + 1 < argc) {
            wstr_copy(args->phone, 64, argv[++i]);
        } else if (wcscmp(arg, L"--client") == 0 && i + 1 < argc) {
            wstr_copy(args->client, 256, argv[++i]);
        } else if (wcscmp(arg, L"--model") == 0 && i + 1 < argc) {
            wstr_copy(args->model, 256, argv[++i]);
        } else if (wcscmp(arg, L"--issue") == 0 && i + 1 < argc) {
            wstr_copy(args->issue, 1024, argv[++i]);
        } else if (wcscmp(arg, L"--accessories") == 0 && i + 1 < argc) {
            wstr_copy(args->acc, 256, argv[++i]);
        } else if (wcscmp(arg, L"--tspl") == 0 && i + 1 < argc) {
            wstr_copy(args->tspl, MAX_PATH, argv[++i]);
        } else if (wcscmp(arg, L"--time") == 0 && i + 1 < argc) {
            wstr_copy(args->time_text, 64, argv[++i]);
        } else if (wcscmp(arg, L"--description") == 0 && i + 1 < argc) {
            wstr_copy(args->description, 2048, argv[++i]);
        } else if (wcscmp(arg, L"--copies") == 0 && i + 1 < argc) {
            int copies = _wtoi(argv[++i]);
            if (copies >= 1 && copies <= 10) {
                args->copies = copies;
            }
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

/* ---------- данные этикетки ---------- */

static void now_string(wchar_t *out, int cch) {
    SYSTEMTIME st;

    GetLocalTime(&st);
    _snwprintf(out, (size_t)cch, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute);
    out[cch - 1] = L'\0';
}

/* description как в web/offline.js: модель. неисправность. комплектация */
static void build_description(const wchar_t *model, const wchar_t *issue, const wchar_t *acc,
                              wchar_t *out, int cch) {
    if (acc != NULL && acc[0] != L'\0') {
        _snwprintf(out, (size_t)cch, L"%ls. %ls. %ls", model, issue, acc);
    } else {
        _snwprintf(out, (size_t)cch, L"%ls. %ls. Без комплектации", model, issue);
    }
    out[cch - 1] = L'\0';
}

static void fill_demo_job(const Args *args, PrintJob *job, int for_print) {
    wchar_t model[256] = L"";
    wchar_t issue[1024] = L"";
    wchar_t acc[256] = L"";
    wchar_t phone[64];

    wstr_copy(phone, 64, args->phone[0] != L'\0' ? args->phone : DEMO_PHONE);
    phone_format(phone, job->phone, 64);

    wstr_copy(model, 256, args->model);
    wstr_copy(issue, 1024, args->issue);
    wstr_copy(acc, 256, args->acc);
    wstr_trim(model);
    wstr_trim(issue);
    wstr_trim(acc);

    if (args->description[0] != L'\0') {
        wstr_copy(job->description, 2048, args->description);
    } else if (model[0] != L'\0' || issue[0] != L'\0') {
        build_description(model, issue, acc, job->description, 2048);
    } else {
        wstr_copy(job->description, 2048, DEMO_DESCRIPTION);
    }

    if (args->client[0] != L'\0') {
        wstr_copy(job->client_name, 256, args->client);
    } else {
        wstr_copy(job->client_name, 256, DEMO_CLIENT);
    }
    wstr_trim(job->client_name);

    if (args->time_text[0] != L'\0') {
        wstr_copy(job->time_str, 64, args->time_text);
    } else if (for_print) {
        now_string(job->time_str, 64);
    } else {
        wstr_copy(job->time_str, 64, DEMO_TIME);
    }

    job->data.phone = job->phone;
    job->data.client_name = job->client_name;
    job->data.time_str = job->time_str;
    job->data.description = job->description;
    job->copies = args->copies > 0 ? args->copies : 1;
}

/* ---------- печать ---------- */

/* Принтер задаётся в labeler.ini ([printer] name). Если там пусто —
 * берём принтер по умолчанию из Windows. */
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
    result = printer_print(job->printer, &job->data, job->copies, error, 512);
    if (result == 0) {
        wstr_copy(g_last_ok, 512, L"Этикетка отправлена");
    } else {
        wstr_copy(g_last_error, 512, error);
    }
    PostMessage(g_app.hwnd, WM_APP_PRINT_DONE, (WPARAM)(result == 0), 0);
    free(job);
    return 0;
}

static void start_print(void) {
    wchar_t phone[64];
    wchar_t client[256];
    wchar_t model[256];
    wchar_t issue[1024];
    wchar_t acc[256];
    wchar_t printer[PRINTER_NAME_MAX];
    PrintJob *job;

    GetWindowTextW(g_app.h_phone, phone, 64);
    wstr_trim(phone);
    if (!phone_is_valid(phone)) {
        ui_set_status(L"Неверный номер: нужен 8XXXXXXXXXX или +7XXXXXXXXXX", STATUS_KIND_ERROR);
        SetFocus(g_app.h_phone);
        return;
    }

    GetWindowTextW(g_app.h_client, client, 256);
    wstr_trim(client);

    GetWindowTextW(g_app.h_model, model, 256);
    wstr_trim(model);
    if (model[0] == L'\0') {
        ui_set_status(L"Введите модель техники", STATUS_KIND_ERROR);
        SetFocus(g_app.h_model);
        return;
    }

    GetWindowTextW(g_app.h_issue, issue, 1024);
    wstr_strip_cr(issue);
    wstr_trim(issue);
    if (issue[0] == L'\0') {
        ui_set_status(L"Опишите характер неисправности", STATUS_KIND_ERROR);
        SetFocus(g_app.h_issue);
        return;
    }

    GetWindowTextW(g_app.h_acc, acc, 256);
    wstr_trim(acc);

    if (!resolve_printer(printer, PRINTER_NAME_MAX)) {
        ui_set_status(L"Принтер не задан: [printer] name в labeler.ini", STATUS_KIND_ERROR);
        return;
    }

    job = (PrintJob *)calloc(1, sizeof(*job));
    if (job == NULL) {
        ui_set_status(L"Не хватило памяти", STATUS_KIND_ERROR);
        return;
    }

    wstr_copy(job->printer, PRINTER_NAME_MAX, printer);
    phone_format(phone, job->phone, 64);
    build_description(model, issue, acc, job->description, 2048);
    wstr_copy(job->client_name, 256, client);
    now_string(job->time_str, 64);
    job->data.phone = job->phone;
    job->data.client_name = job->client_name;
    job->data.time_str = job->time_str;
    job->data.description = job->description;
    job->copies = 1;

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

/* Разбирает "`", "win+`", "ctrl+alt+l", "none". 0 — клавиша отключена или строка кривая. */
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

    /* Клавиша без модификатора разрешена: одиночный ` перехватывается системно,
     * поэтому в других программах этот символ набрать не получится. */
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
    /* Поверх остальных окон: оператор ждёт форму, а не ищет её в панели задач. */
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    /* Только при появлении из трея: если окно уже на экране, не сбиваем
     * оператору поле и выделение. */
    if (!was_visible && g_app.h_phone != NULL) {
        SetFocus(g_app.h_phone);
        SendMessageW(g_app.h_phone, EM_SETSEL, 0, -1);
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

/* Прячет окно в трей. Иконку добавляем при первом скрытии, иначе окно
 * пропало бы бесследно: горячая клавиша работает, а найти программу негде. */
static void hide_app_window(HWND hwnd) {
    if (!g_tray_added) {
        tray_add(hwnd);
    }
    ShowWindow(hwnd, SW_HIDE);
}

/* Горячая клавиша — переключатель: окно на экране → в трей, иначе → на экран. */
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
    /* Без SetForegroundWindow меню не закроется по клику мимо. */
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
}

/* ---------- окно ---------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    /* Explorer перезапустился — иконку в трее надо добавить заново. */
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

        if (id == IDM_TRAY_SHOW) {
            show_app_window(hwnd);
            return 0;
        }
        if (id == IDM_TRAY_EXIT) {
            DestroyWindow(hwnd);
            return 0;
        }

        /* Enter и Ctrl+Enter приходят сюда акселератором как IDOK: печатаем
         * одну этикетку из любого поля. */
        if (id == IDOK) {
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
        if ((HWND)lp == g_app.h_status) {
            COLORREF color = RGB(0x55, 0x55, 0x55);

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
                break;
            }
            SetTextColor((HDC)wp, color);
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;

    case WM_APP_PRINT_DONE:
        ui_set_busy(FALSE);
        if (wp != 0) {
            ui_set_status(g_last_ok, STATUS_KIND_OK);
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
        /* Запущенный с --hidden (или уже побывавший в трее) живёт в трее:
         * крестик прячет, выходит только через меню трея, иначе горячая
         * клавиша перестала бы работать. */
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
    /* Enter и Ctrl+Enter — печать одной этикетки из любого поля. Shift+Enter
     * не трогаем: в «Неисправности» это перенос строки. */
    ACCEL accel[2] = {
        {FVIRTKEY, VK_RETURN, IDOK},
        {FVIRTKEY | FCONTROL, VK_RETURN, IDOK},
    };
    HACCEL hotkeys = CreateAcceleratorTableW(accel, 2);

    /* Второй экземпляр не нужен: он не зарегистрирует хоткей. Вместо этого
     * показываем уже запущенное окно. */
    mutex = CreateMutexW(NULL, TRUE, L"Local\\VTIHubLabelerInstance");
    if (mutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(WINDOW_CLASS, NULL);

        if (existing != NULL) {
            /* Повторный запуск показывает окно, а не переключает его: иначе
             * клик по ярлыку при видимой форме прятал бы её. */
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

    /* Принтер в окне не выбирается: он берётся из labeler.ini. Показываем
     * оператору, куда пойдёт печать. */
    {
        wchar_t printer[PRINTER_NAME_MAX];

        if (resolve_printer(printer, PRINTER_NAME_MAX)) {
            wchar_t text[PRINTER_NAME_MAX + 32];

            _snwprintf(text, PRINTER_NAME_MAX + 32, L"Готово. Принтер: «%ls»", printer);
            text[PRINTER_NAME_MAX + 31] = L'\0';
            ui_set_status(text, STATUS_KIND_IDLE);
        } else {
            ui_set_status(L"Принтер не задан: [printer] name в labeler.ini", STATUS_KIND_ERROR);
        }
    }

    g_start_hidden = (show == SW_HIDE);
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (g_start_hidden) {
        tray_add(hwnd);
    }

    if (parse_hotkey(g_app.cfg.hotkey, &mods, &vk)) {
        /* MOD_NOREPEAT: удержание клавиши не должно дёргать окно туда-сюда. */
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

/* HKCU\...\Run: "путь\labeler.exe" --hidden. Прав администратора не нужно. */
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

static int run_cli(const Args *args) {
    PrintJob job;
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

    ZeroMemory(&job, sizeof(job));
    fill_demo_job(args, &job, 0);

    if (args->tspl[0] != L'\0') {
        fill_demo_job(args, &job, 1);
        /* Бот подписывает вторую строку «Принял(а):», как в PDF-этикетке. */
        job.data.client_prefix = L"Принял(а): ";
        if (tspl_write(args->tspl, &job.data, args->dpi, args->copies) == 0) {
            wchar_t text[MAX_PATH + 64];

            _snwprintf(text, MAX_PATH + 64, L"OK: TSPL-задание сохранено в %ls",
                       args->tspl);
            text[MAX_PATH + 63] = L'\0';
            console_line(text);
        } else {
            console_line(L"Ошибка: не удалось записать TSPL-файл");
            exit_code = 1;
        }
        return exit_code;
    }

    if (args->preview[0] != L'\0') {
        if (preview_bmp(args->preview, &job.data, args->dpi) == 0) {
            wchar_t text[MAX_PATH + 64];

            _snwprintf(text, MAX_PATH + 64, L"OK: превью сохранено в %ls", args->preview);
            text[MAX_PATH + 63] = L'\0';
            console_line(text);
        } else {
            console_line(L"Ошибка: не удалось записать BMP");
            exit_code = 1;
        }
    }

    if (args->print_test) {
        wchar_t printer[PRINTER_NAME_MAX];
        wchar_t error[512];

        fill_demo_job(args, &job, 1);
        if (!resolve_printer(printer, PRINTER_NAME_MAX)) {
            console_line(L"Ошибка: принтер не задан в labeler.ini и не найден по умолчанию");
            return 1;
        }
        error[0] = L'\0';
        if (printer_print(printer, &job.data, 1, error, 512) == 0) {
            wchar_t text[400];

            _snwprintf(text, 400, L"OK: тестовая этикетка отправлена на «%ls»", printer);
            text[399] = L'\0';
            console_line(text);
        } else {
            wchar_t text[600];

            _snwprintf(text, 600, L"Ошибка печати: %ls", error);
            text[599] = L'\0';
            console_line(text);
            exit_code = 1;
        }
    }

    return exit_code;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE previous, PWSTR cmdline, int show) {
    Args args;

    (void)previous;
    (void)cmdline;

    parse_args(&args);
    label_load_fonts(inst);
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

    if (args.preview[0] != L'\0' || args.print_test || args.list_printers ||
        args.tspl[0] != L'\0') {
        console_attach();
        return run_cli(&args);
    }

    if (args.install_autostart || args.remove_autostart) {
        int enable = args.install_autostart;

        console_attach();
        if (autostart_set(enable)) {
            console_line(enable ? L"Автозагрузка включена: labeler.exe --hidden"
                                : L"Автозагрузка выключена");
        } else {
            console_line(L"Не удалось изменить автозагрузку");
        }
        return 0;
    }

    return run_gui(inst, args.hidden ? SW_HIDE : show);
}
