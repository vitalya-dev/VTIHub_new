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
#include "util.h"

#define WINDOW_CLASS L"VTIHubLabeler"
#define WINDOW_TITLE L"Печать этикеток — VTIHub"
#define APP_ICON_ID 1
#define MAX_PRINTERS 64
#define PRINTER_NAME_MAX 256

App g_app;

static wchar_t g_last_error[512];
static wchar_t g_last_ok[512];

static const wchar_t *ACC_NAMES[4] = {L"БП", L"Сумка", L"Кабель", L"Мышь"};

static const wchar_t *DEMO_PHONE = L"+7 (999) 123-45-67";
static const wchar_t *DEMO_OPERATOR = L"Иван Иванов";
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
    wchar_t model[256];
    wchar_t issue[1024];
    wchar_t acc[256];
    int print_test;
    int list_printers;
    int help;
    int dpi;
} Args;

typedef struct {
    wchar_t printer[PRINTER_NAME_MAX];
    wchar_t phone[64];
    wchar_t operator_name[64];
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
    console_line(L"  labeler.exe --phone 89991234567 --model \"Lenovo\" --issue \"Не включается\"");
    console_line(L"  labeler.exe --accessories \"БП\"     комплектация для --preview/--print-test");
    console_line(L"  labeler.exe --dpi 203              DPI для --preview (по умолчанию 203)");
    console_line(L"");
    console_line(L"В окне: Tab/Shift+Tab — переход по полям, Enter — печать x1,");
    console_line(L"Shift+Enter в «Неисправности» — перенос строки.");
}

/* ---------- аргументы ---------- */

static void parse_args(Args *args) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    ZeroMemory(args, sizeof(*args));
    args->dpi = 203;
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
        } else if (wcscmp(arg, L"--model") == 0 && i + 1 < argc) {
            wstr_copy(args->model, 256, argv[++i]);
        } else if (wcscmp(arg, L"--issue") == 0 && i + 1 < argc) {
            wstr_copy(args->issue, 1024, argv[++i]);
        } else if (wcscmp(arg, L"--accessories") == 0 && i + 1 < argc) {
            wstr_copy(args->acc, 256, argv[++i]);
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

    if (model[0] != L'\0' || issue[0] != L'\0') {
        build_description(model, issue, acc, job->description, 2048);
    } else {
        wstr_copy(job->description, 2048, DEMO_DESCRIPTION);
    }

    if (for_print) {
        wstr_copy(job->operator_name, 64, L"WEB");
        now_string(job->time_str, 64);
    } else {
        wstr_copy(job->operator_name, 64, DEMO_OPERATOR);
        wstr_copy(job->time_str, 64, DEMO_TIME);
    }

    job->data.phone = job->phone;
    job->data.operator_name = job->operator_name;
    job->data.time_str = job->time_str;
    job->data.description = job->description;
    job->copies = 1;
}

/* ---------- печать ---------- */

static unsigned __stdcall print_worker(void *param) {
    PrintJob *job = (PrintJob *)param;
    wchar_t error[512];
    int result;

    error[0] = L'\0';
    result = printer_print(job->printer, &job->data, job->copies, error, 512);
    if (result == 0) {
        _snwprintf(g_last_ok, 512, L"Напечатано: %d шт.", job->copies);
        g_last_ok[511] = L'\0';
    } else {
        wstr_copy(g_last_error, 512, error);
    }
    PostMessage(g_app.hwnd, WM_APP_PRINT_DONE, (WPARAM)(result == 0), 0);
    free(job);
    return 0;
}

static void add_accessory(int index) {
    wchar_t current[512];
    wchar_t updated[1024];
    const wchar_t *name = ACC_NAMES[index];
    int found = 0;

    GetWindowTextW(g_app.h_acc, current, 512);
    wstr_trim(current);

    if (current[0] == L'\0') {
        wstr_copy(updated, 1024, name);
    } else {
        wchar_t copy[512];
        wchar_t *part;

        wstr_copy(copy, 512, current);
        part = copy;
        while (part != NULL && *part != L'\0') {
            wchar_t *comma = wcschr(part, L',');
            if (comma != NULL) {
                *comma = L'\0';
            }
            wstr_trim(part);
            if (_wcsicmp(part, name) == 0) {
                found = 1;
                break;
            }
            part = (comma != NULL) ? comma + 1 : NULL;
        }
        if (found) {
            return;
        }
        _snwprintf(updated, 1024, L"%ls, %ls", current, name);
        updated[1023] = L'\0';
    }

    SetWindowTextW(g_app.h_acc, updated);
    SetFocus(g_app.h_acc);
}

static void start_print(int copies) {
    wchar_t phone[64];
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

    if (!ui_current_printer(printer, PRINTER_NAME_MAX)) {
        ui_set_status(L"Принтер не выбран", STATUS_KIND_ERROR);
        SetFocus(g_app.h_printer);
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
    wstr_copy(job->operator_name, 64, L"WEB");
    now_string(job->time_str, 64);
    job->data.phone = job->phone;
    job->data.operator_name = job->operator_name;
    job->data.time_str = job->time_str;
    job->data.description = job->description;
    job->copies = copies;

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

/* ---------- окно ---------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        ui_init(hwnd);
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        /* Enter и Ctrl+Enter приходят сюда акселератором как IDOK: печатаем x1
         * из любого поля. Если фокус на кнопке — нажимаем именно её. */
        if (id == IDOK) {
            HWND focus = GetFocus();
            int i;

            /* Открытый список принтеров: Enter выбирает пункт, а не печатает. */
            if (focus == g_app.h_printer &&
                SendMessageW(g_app.h_printer, CB_GETDROPPEDSTATE, 0, 0)) {
                SendMessageW(g_app.h_printer, WM_KEYDOWN, VK_RETURN, 0);
                SendMessageW(g_app.h_printer, WM_KEYUP, VK_RETURN, 0);
                return 0;
            }
            for (i = 0; i < 3; i++) {
                if (focus == g_app.h_print_btn[i]) {
                    if (!g_app.busy) {
                        start_print(i + 1);
                    }
                    return 0;
                }
            }
            for (i = 0; i < 4; i++) {
                if (focus == g_app.h_acc_btn[i]) {
                    add_accessory(i);
                    return 0;
                }
            }
            if (!g_app.busy) {
                start_print(1);
            }
            return 0;
        }

        if (id >= IDC_PRINT_BASE && id < IDC_PRINT_BASE + 3 && code == BN_CLICKED) {
            if (!g_app.busy) {
                start_print(id - IDC_PRINT_BASE + 1);
            }
            return 0;
        }
        if (id >= IDC_ACC_BASE && id < IDC_ACC_BASE + 4 && code == BN_CLICKED) {
            add_accessory(id - IDC_ACC_BASE);
            return 0;
        }
        if (id == IDC_PRINTER && code == CBN_SELCHANGE) {
            ui_save_printer_choice();
            return 0;
        }
        break;
    }

    case WM_CTLCOLORSTATIC:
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

    case WM_DESTROY:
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
    /* Enter и Ctrl+Enter — печать x1 из любого поля. Shift+Enter не трогаем:
     * в «Неисправности» это перенос строки. */
    ACCEL accel[2] = {
        {FVIRTKEY, VK_RETURN, IDOK},
        {FVIRTKEY | FCONTROL, VK_RETURN, IDOK},
    };
    HACCEL hotkeys = CreateAcceleratorTableW(accel, 2);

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

    ui_fill_printers();
    ui_apply_saved_printer();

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
    return 0;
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
        wstr_copy(printer, PRINTER_NAME_MAX, g_app.cfg.printer);
        if (printer[0] == L'\0' && !printer_default(printer, PRINTER_NAME_MAX)) {
            console_line(L"Ошибка: не удалось определить принтер по умолчанию");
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

    if (args.preview[0] != L'\0' || args.print_test || args.list_printers) {
        console_attach();
        return run_cli(&args);
    }

    return run_gui(inst, show);
}
