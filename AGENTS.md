# AGENTS.md

Инструкции для AI-агентов и людей, которые работают с этим репозиторием.

## Что это

Telegram-бот приёмки техники (`@VTIHubBot`) + мини-приложение (Telegram Web App) для оформления заявок.

- Бот принимает данные из Web App, генерирует TSPL-задание этикетки 57×40 мм с QR-кодом (`ticket_….prn` через `labeler.exe --tspl`), отправляет его документом пользователю и (опционально) в общий канал. Без `labeler.exe` — fallback на PDF-этикетку (ReportLab).
- Отдельная фоновая задача следит за внешней SQLite-базой заявок и публикует новые кейсы в канал.
- Кнопки `🖨️ x1/x2/x3` печатают этикетку локально: для `.prn` — скачивают TSPL-задание из Telegram и шлют raw в очередь принтера (`WritePrinter`, без драйвера и SumatraPDF); для старых PDF — TSPL через labeler или fallback PDF через SumatraPDF/PDFXCview.
- Фронтенд (`web/ticket_app.html/css/js`) раздаётся через GitHub Pages: <https://vitalya-dev.github.io/VTIHub_new/web/ticket_app.html>.
- Кнопка «🧾 Акт выполненных работ» открывает `web/act_app.html`: позиции (название/кол-во/цена) и дата, бот присылает JSON-документ `act_*.json` с позициями в caption и кнопкой «🖨️ Печать». Каждый отправленный акт сохраняется ботом в общую базу Cloudflare D1 через воркер (`POST /acts`); ошибка сохранения не мешает отправке. История в форме грузится из базы (`GET /acts`, поиск `?q=`), у записи есть «🆕 Создать на основе» (копирует позиции в форму, дата при отправке — текущая) и «🗑» (удаление). Если база недоступна — fallback на локальную историю в `localStorage` (`actHistory`, последние 20). API воркера открыт по URL, без секретов. Печать — `acter.exe --print` на чековый принтер (`VTIHUB_ACTER`, по умолчанию `acter/acter.exe`); JSON скачивается из сообщения, от `pdf_cache` печать не зависит. В канал акты не отправляются.
- Оффлайн-режим (`web/offline.html/css/js` + `vtihub/offline_server.py`): локальная страница в браузере для печати этикеток без интернета и Telegram.

## Структура

```
VTIHubBot.py            тонкая точка входа: asyncio.run(main())
web/
  ticket_app.html       разметка Web App
  ticket_app.css        стили
  ticket_app.js         форма, история в localStorage, статус бота
  offline.html          локальная страница оффлайн-печати
  offline.css           стили оффлайн-страницы
  offline.js            форма и отправка на локальный сервер
vtihub/
  config.py             Settings + argparse + .env/env
  db.py                 read-only доступ к внешней SQLite
  state.py              last_processed_id с hash-защитой
  formatting.py         телефон, хештеги, escape_html
  tickets.py            caption, клавиатура, отправка, обработка кейса из БД
  label.py              генерация PDF (ReportLab + QR)
  printing.py           печать: TSPL raw через labeler.exe, fallback PDF (SumatraPDF/PDFXCview)
  heartbeat.py          пинг Cloudflare Worker раз в 60 секунд
  watcher.py            мониторинг SQLite и публикация новых кейсов
  handlers.py           /start, текст, web_app_data
  offline_server.py     локальный aiohttp-сервер оффлайн-печати
  app.py                dispatcher, startup/shutdown, retry, очистка кэша
  assets/
    consola.ttf         шрифт этикетки и акта (PDF; labeler/acter — системный Consolas)
    consolab.ttf        жирный шрифт этикетки и акта
    TerminusTTF-Regular.ttf  старый шрифт (не используется)
    TerminusTTF-Bold.ttf     старый шрифт (не используется)
worker/                 Cloudflare Worker: heartbeat/status + API актов в D1 (деплой в дашборде)
labeler/                нативная утилита печати (C, Win32 + GDI), отдельный exe
  main.c                WinMain, разбор аргументов, поток печати
  ui.c                  окно и контролы
  label.c               геометрия и отрисовка этикетки (общая для печати и превью)
  printer.c             DEVMODE 57x40 мм, список принтеров, StartDoc/EndDoc
  preview.c             рендер этикетки в BMP без принтера
  tspl.c                TSPL/TSPL2-задание (1-битная картинка) для прямой RAW-печати ботом
  config.c              labeler.ini рядом с exe
  phone.c               валидация и форматирование телефона
  qrcodegen.c           QR-код (Project Nayuki, MIT)
  labeler.ico           иконка окна и exe
  build.sh              кросс-сборка mingw-w64
```

## Запуск

```bash
python -m venv venv
venv/bin/pip install -r requirements.txt   # Windows: venv\Scripts\pip.exe
```

Секреты — в `.env` в корне (он в `.gitignore`, шаблон — `.env.example`):

```env
VTIHUB_TOKEN=123456789:AA...
VTIHUB_DB=\\server\share\cases.db
VTIHUB_CHANNEL=-1001234567890
VTIHUB_PRINTER=\\server\printer
VTIHUB_SUMATRA_PATH=C:\Program Files\SumatraPDF\SumatraPDF.exe
# опционально: путь к labeler.exe для прямой TSPL-печати (по умолчанию labeler/labeler.exe)
# VTIHUB_LABELER=C:\VTIHub_new\labeler\labeler.exe
```

Запуск:

```bash
python VTIHubBot.py                 # всё из .env
python VTIHubBot.py --db ""         # без мониторинга БД (отладка Web App)
python VTIHubBot.py --offline       # локальная страница печати, без Telegram
```

Приоритет настроек: **CLI > переменные окружения > `.env` > дефолты**.

Без `--channel`/`VTIHUB_CHANNEL` кейсы из БД только генерируют PDF и никуда не отправляются. Без `--print` печать отвечает «принтер не настроен».

### Оффлайн-печать

Нужна на случай, когда нет интернета или Telegram недоступен, а этикетки печатать надо.

```bash
python VTIHubBot.py --offline                  # http://127.0.0.1:8765
python VTIHubBot.py --offline --print "\\server\printer"
python VTIHubBot.py --offline --offline-port 9000
```

- Токен бота в этом режиме не нужен: он не требует `VTIHUB_TOKEN`.
- Принтер берётся из `--print` / `VTIHUB_PRINTER`, SumatraPDF — из `VTIHUB_SUMATRA_PATH`.
- Страница (`web/offline.html`) отдаётся локальным aiohttp-сервером; поля как в боте — телефон, модель, характер неисправности, комплектация; кнопки `🖨️ x1/x2/x3`.
- На этикетке оператор — фиксированный `WEB`.
- Параметры сервера: `VTIHUB_OFFLINE_HOST` (по умолчанию `127.0.0.1`), `VTIHUB_OFFLINE_PORT` (по умолчанию `8765`), `VTIHUB_OFFLINE=1` — включить режим без флага.
- Сервер слушает только localhost, наружу не выставляется. Временные PDF удаляются после печати.

### Печать этикеток на C (labeler)

Отдельный инструмент для рабочего ПК, к которому подключён принтер: один
`labeler.exe` без Python, браузера и SumatraPDF. Python-режим `--offline` при
этом не трогается.

```bash
./labeler/build.sh                       # кросс-сборка mingw-w64 → labeler/labeler.exe
labeler.exe                              # окно
labeler.exe --print-test                 # тестовая этикетка на принтер по умолчанию
labeler.exe --list-printers              # локальные принтеры, отметить принтер по умолчанию
labeler.exe --preview out.bmp            # рендер этикетки в BMP без принтера
labeler.exe --tspl out.prn --phone 89991234567 --client "@ivan" --time "2026-12-19 16:20" --description "Lenovo. Не включается"
                                         # TSPL-задание для прямой печати ботом (без принтера), --copies N
```

- Печать `.prn` (новые заявки): в сообщении лежит готовое TSPL-задание (генерируется `labeler.exe --tspl` при создании заявки). По кнопке бот берёт файл из `pdf_cache` или скачивает из Telegram, заменяет `PRINT 1,1` на `PRINT N,1` и шлёт байты в очередь принтера (`winspool`: `OpenPrinter` → `StartDocPrinter` datatype `RAW` → `WritePrinter`). Ни labeler, ни PDF, ни драйвер, ни SumatraPDF в момент печати не нужны — работает даже после очистки кэша. Превью этикетки Telegram не показывает, данные видны в caption сообщения.
- Старые/fallback заявки: если у документа `.pdf` (нет `labeler.exe` при создании), при печати используется sidecar `.json` рядом с PDF (если есть) для TSPL через `labeler.exe`, иначе — прежний PDF + SumatraPDF/PDFXCview. В TSPL-режиме вторая строка подписана «Принял(а): » (как в прежнем PDF), в окне labeler — «Клиент: ».
- TSPL-задание: `SIZE 57 mm,40 mm`, `GAP 2 mm,0 mm`, `DIRECTION 0`, `REFERENCE 0,0`, `SPEED 4`, `DENSITY 8`, `CLS`, `BITMAP 0,0,57,320,0,<1-битные данные 456×320 дот>` (бинарь, не hex), `PRINT copies,1`. На 2120TL (проверено печатью) бит `0` = чёрная точка, `1` = белая — данные инвертированы относительно «чёрный пиксель = 1».

- Сборка требует MinGW-w64 (`x86_64-w64-mingw32-gcc` + `windres`): WinLibs
  MinGW-w64 с <https://winlibs.com/> (x86_64, UCRT, POSIX threads, SEH) или
  MSYS2 (`pacman -S mingw-w64-gcc`). На рабочем ПК уже распакован в
  `C:\Tools\mingw64`. Если `bin` не в `PATH`, перед запуском `build.sh`:
  `$env:PATH = "C:\Tools\mingw64\bin;$env:PATH"` и запускать через Git Bash
  (`& "C:\Program Files\Git\bin\bash.exe" labeler/build.sh`). Предупреждение
  линкера `.rsrc merge failure: multiple non-default manifests` — норма.
- Печать идёт напрямую через GDI: `DEVMODE` с `DMPAPER_USER` 57×40 мм, `StartDoc` →
  `StartPage` → `label_draw` → `EndPage` → `EndDoc`. Ни PDF, ни внешних программ.
- Принтер в окне не выбирается: имя берётся из `[printer] name` в `labeler.ini` рядом с exe.
  Если ключа нет — принтер по умолчанию из Windows. Имя показывается в строке статуса окна;
  для разового запуска/`--print-test` его переопределяет `--printer`.
- Управление с клавиатуры: `Tab`/`Shift+Tab` — поля, `Enter` — печать одной этикетки,
  `Shift+Enter` в «Неисправности» — перенос строки. Кнопок в окне нет: подсказки
  выведены статиком `IDC_HINT` под полями. `Enter` и `Ctrl+Enter` заданы акселераторами как
  `IDOK`, поэтому срабатывают раньше контрола и одинаково работают в любом поле;
  `Shift+Enter` акселератор не перехватывает, и строка переносится. `Tab` из
  многострочного поля переводит подкласс `issue_edit_proc` — иначе `DLGC_WANTALLKEYS`
  запирает фокус.
- Геометрия и кегли перенесены из `vtihub/label.py`; расхождения сверены по координатам
  текста в `test_label.pdf` (`pdftotext -bbox`). При правке вёрстки менять оба места.
- Шрифт этикетки — системный Consolas (тот же, что в PDF-версии); в exe шрифты
  не встраиваются.
- Иконка `labeler.ico` встроена ресурсом `1 ICON` и грузится `LoadImageW`
  отдельно для большого и малого размера; при неудаче — стандартная иконка Windows.
- Горячая клавиша — глобальный `RegisterHotKey` по `[hotkey] combo` из `labeler.ini`
  (по умолчанию `` ` `` — одиночная клавиша с `ё`/`~`, модификатор не обязателен).
  Нажатие переключает окно: видимое прячет в трей, скрытое показывает. `--hidden`
  запускает свёрнутым в трей, `--install-autostart`
  прописывает `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` с `--hidden`;
  крестик прячет окно в трей, выход — через меню трея. Повторный запуск
  показывает окно первого экземпляра (мьютекс `Local\VTIHubLabelerInstance`).
- `--preview` — единственный способ проверить вёрстку без принтера; на Linux
  запускается через Wine: `WINEPREFIX=... wine labeler.exe --preview out.bmp`.
- Рабочая копия `labeler.exe` лежит на `priemka` (`C:\Users\Admin\Desktop\labeler.exe`);
  после каждой новой фичи в labeler пересобрать и перезалить туда (см. «Деплой»).

## Настройка рабочей машины (Windows)

Чек-лист для агента, который разворачивает бота на рабочем ПК с принтером этикеток.

### 1. Зависимости

Нужны: Windows 10/11, Python 3.12+ (проверено на 3.14), Git, SumatraPDF, доступ к Samba-шаре с принтером.

```powershell
git clone git@github.com:vitalya-dev/VTIHub_new.git
cd VTIHub_new
python -m venv venv
venv\Scripts\python.exe -m pip install -r requirements.txt
```

### 2. `.env`

```powershell
Copy-Item .env.example .env
notepad .env
```

Минимум для боевого запуска:

```env
VTIHUB_TOKEN=123456789:AA...
VTIHUB_DB=\\server\share\cases.db
VTIHUB_CHANNEL=-1001234567890
VTIHUB_PRINTER=\\server\printer
VTIHUB_SUMATRA_PATH=C:\Program Files\SumatraPDF\SumatraPDF.exe
```

- UNC-пути пишутся как есть, с двумя обратными слэшами в начале: `\\server\share`.
- Кавычки вокруг значений не обязательны; парсер их снимает.
- `VTIHUB_STATE_SECRET` желательно заменить на свою строку: от неё зависит защита `bot_data/last_processed_id_*.json`.
- В git `.env` не попадает. Не коммитить.

### 3. Принтер и SumatraPDF

1. Проверить доступ к шаре: `net view \\server` или открыть `\\server` в Проводнике.
2. Убедиться, что принтер установлен и печатает тестовую страницу Windows.
3. В свойствах принтера выставить:
   - бумага **57×40 мм**;
   - масштаб **100% / Actual size** (не «Fit to page»);
   - зазор между этикетками (обычно **2 мм**).
4. Установить SumatraPDF (путь по умолчанию `C:\Program Files\SumatraPDF\SumatraPDF.exe`).
5. Проверить печать из CLI:

```powershell
venv\Scripts\python.exe -m vtihub.label
& "C:\Program Files\SumatraPDF\SumatraPDF.exe" -print-to "\\server\printer" -silent -print-settings "1x" test_label.pdf
```

Если этикетка выходит с полями/сдвигом — виноват драйвер/масштаб, а не код. Вместо UNC-имени можно указать локальное имя принтера, как оно видно в «Принтеры и сканеры».

### 4. Запуск и приёмка

```powershell
venv\Scripts\python.exe VTIHubBot.py
```

Ожидаемый лог:

```
✅ Соединение установлено! Бот @... готов.
Запускаем heartbeat задачу...
Начинаем мониторинг базы данных: ...
```

Проверка в Telegram:

1. `/start` → **📄 Новая Заявка** → отправить форму → приходит `.prn` (TSPL-задание) с caption заявки; при отсутствии `labeler.exe` — PDF на одну страницу.
2. Нажать **🖨️ x1** → печатается одна этикетка, в логе нет ошибок.
3. Выключить принтер → нажать 🖨️ → должно прийти «❌ Не удалось напечатать», в логе — `код выхода`/таймаут. Это подтверждает, что ошибки не маскируются.

### 5. Автозапуск (Планировщик задач)

На рабочей машине бот запускается задачей планировщика (имя задачи — `3`, корневая папка), которая поднимает ConEmu с окном консоли:

- **Действие**: `C:\Program Files\ConEmu\ConEmu64.exe`
- **Аргументы**: `-StartTSA -run C:\VTIHub_new\venv\Scripts\python.exe VTIHubBot.py --token "..." --print "\\server\printer" --channel "-100..." --db "\\server\share\cases.db"`
- **Рабочая папка**: `C:\VTIHub_new`
- **Условие**: «Выполнять только при входе пользователя» (`LogonType Interactive`) — иначе окно ConEmu не появится.

Окно ConEmu при старте свёрнуто в панель задач: развернуть, чтобы видеть лог. Токен в аргументах задачи тот же, что в `.env`; в репозиторий его не коммитить.

Перезапуск:

```powershell
Stop-ScheduledTask  -TaskName '3'   # остановить
Start-ScheduledTask -TaskName '3'   # запустить
Get-ScheduledTask   -TaskName '3' | Select-Object State
```

Перед запуском убедиться, что нет другого экземпляра (иначе `409 Conflict`):

```powershell
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*VTIHubBot.py*' -and $_.CommandLine -notlike '*--offline*' } |
  Select-Object ProcessId, CommandLine
```

Оффлайн-сервер поднимается отдельной задачей `VTIHubBot Offline` (`wscript scripts\offline_hidden.vbs`) и перезапускается так же.

### 6. Автозапуск (NSSM, альтернатива)

```powershell
nssm install VTIHubBot "C:\VTIHub_new\venv\Scripts\python.exe" "C:\VTIHub_new\VTIHubBot.py"
nssm set VTIHubBot AppDirectory "C:\VTIHub_new"
nssm set VTIHubBot AppStdout "C:\VTIHub_new\logs\bot.log"
nssm set VTIHubBot AppStderr "C:\VTIHub_new\logs\bot.err.log"
nssm start VTIHubBot
```

Перед этим создать `logs`. Пути к шрифтам, кэшу и `.env` считаются от файлов проекта, поэтому рабочая папка не критична, но логи удобнее держать в проекте.

### 7. Обновление

```powershell
git pull
venv\Scripts\python.exe -m pip install -r requirements.txt
Stop-ScheduledTask  -TaskName '3'
Start-ScheduledTask -TaskName '3'
```

Нельзя запускать два экземпляра с одним токеном: Telegram вернёт `409 Conflict`, а старт дополнительно делает `delete_webhook(drop_pending_updates=True)`.

## Чековый принтер SEWOO SLK-TL122 (USB)

Локальный принтер чеков на рабочей машине (не путать с этикеточным 2120TL).

- **Устройство**: `SEWOO LKT Series` (`USBPRINT\SEWOO_LKT_SERIES\...`, USB `VID_0525&PID_A700`), модель по наклейке — `SLK-TL122` (180 dpi).
- **Драйвер**: SEWOO TECH Lite Printer Driver 4.70 (180 dpi). В установщике модели `SLK-TL122` нет — выбирается `SLK-TL120` (тот же UniDrv-драйвер, GPD `LKNEW4.GPD`). Очередь создаётся как `SLK-TL120`, порт `USBPOS0`, монитор `SWPOS Port Monitor`.
- **203-DPI драйвер** (`THERMAL Printer 203-DPI Driver 4.70`, `LK2034.GPD`) — только для 203 dpi-версии; настройки плотности в нём тоже нет, ставить на 180 dpi-принтер не нужно (поедет геометрия).
- **Плотность**: в драйвере и в прошивке не настраивается (в self-test меню вместо ECO MODE выводится `SELECT BAUDRATE MODE`). Задаётся ESC/POS-командой `DC2 # n` (hex `12 23 n`): плотность = `50% + 5% * (n & 0x1F)`, максимум при `n = 31` (`1F`) → 205%. Команда `ESC 7 n1 n2 n3` (нагрев/интервал) на этом принтере визуально разницы не дала.
- **Патч драйвера для постоянной плотности 205%**: в `C:\Windows\System32\spool\drivers\x64\3\LKNEW4.GPD` в `*Command: CmdSelect` всех опций `*Feature: PaperSize` (`*Order: DOC_SETUP.7`) прописано `*Cmd: "<12 23 1F>"`. После переустановки драйвера патч слетает — повторить и перезапустить службу Spooler.
- **Проверка**: `Get-Printer -Name 'SLK-TL120'`, тест из Windows (`"text" | Out-Printer -Name 'SLK-TL120'`); raw-печать через `WritePrinter` с `datatype RAW` (например, `DC2 # 31` + текст в CP866 после `ESC t 17`) для проверки плотности/кириллицы.
- **Self-test**: выключить, зажать FEED, включить; в меню `SELECT MODE BY BUTTON` не выбирать baudrate (подождать 5–6 секунд для выхода).

## Правила разработки

- **Не коммитить секреты.** Токен только в `.env`. Если токен попал в git — его нужно перевыпустить у @BotFather.
- **БД открывается только на чтение** (`mode=ro`). Никогда не писать во внешнюю базу.
- **Экранировать пользовательский ввод** перед вставкой в Telegram HTML и ReportLab `Paragraph`: `vtihub.formatting.escape_html()`. Иначе `<`/`&` ломают сообщение или PDF.
- **Не доверять именам файлов из Telegram**: только `os.path.basename()` внутри `pdf_cache`.
- **Тексты логов и комментариев — на русском**, идентификаторы — на английском.
- **Логика не дублируется**: caption/клавиатура/отправка — в `tickets.py`, обработка пачки кейсов — в `watcher._process_batch`.
- Runtime-папки `bot_data/` и `pdf_cache/` не коммитятся. `last_processed_id` двигается даже при неудачной отправке — это осознанно.
- `vtihub/label.py` ищет шрифты в `vtihub/assets/` относительно своего файла, а не относительно cwd.
- Этикетка всегда **одна страница**: описание автоматически уменьшается (9→6 pt), при переполнении обрезается с `…`.
- Печать идёт через Windows-спулер: новые заявки — TSPL raw из `.prn` (`WritePrinter` datatype `RAW`), старые PDF — TSPL через `labeler.exe --tspl` либо fallback PDF через SumatraPDF (`-print-to`) или PDFXCview. `returncode`/ошибки спулера проверяются, ошибка не маскируется под успех.

## Проверка перед коммитом

```bash
venv/bin/python -m compileall -q VTIHubBot.py vtihub
venv/bin/python -c "from vtihub.app import build_dispatcher; from vtihub.config import load_settings; build_dispatcher(load_settings(['--token','test']))"
venv/bin/python -m vtihub.label   # создаст test_label.pdf (артефакт, игнорируется git)
node --check web/ticket_app.js
node --check web/offline.js
./labeler/build.sh
./labeler/build.sh >/dev/null && echo "labeler собран"
```

Автотестов пока нет. Для изменений в БД/watcher можно поднять временную SQLite (см. историю коммитов) и прогнать `monitor_database` с фейковым ботом.

## Деплой

- **Фронтенд**: пуш в `master` → GitHub Pages пересобирается автоматически. Проверка:
  `curl -I https://vitalya-dev.github.io/VTIHub_new/web/ticket_app.css` (должно быть 200).
  Если в Telegram виден старый UI — это кэш webview; помогает повторное открытие, либо `?v=N` в `VTIHUB_WEB_APP_URL`.
- **Бот**: запускается задачей планировщика (`3`, ConEmu) на рабочей машине с Windows. Для печати нужен свежий `labeler/labeler.exe` (путь `VTIHUB_LABELER`/`--labeler`, по умолчанию `labeler/labeler.exe` в репозитории; exe в git не хранится — пересобрать `./labeler/build.sh` или скопировать). Если exe нет — fallback на SumatraPDF/PDFXCview. После `git pull` — пересборка labeler при необходимости и перезапуск задачи (см. п. 5).
- **Печать**: принтер TSC/Xprinter 2120TL (203 dpi) расшарен по Samba (`\\server\printer`). Основной путь бота — TSPL raw в очередь принтера; для fallback нужен SumatraPDF (`VTIHUB_SUMATRA_PATH` или стандартные папки), при отсутствии — PDFXCview. Для fallback в драйвере принтера один раз выставить бумагу 57×40 мм, масштаб 100% (Actual size) и зазор ролика (обычно 2 мм).
- **labeler.exe**: собирается `./labeler/build.sh`, на рабочий ПК копируется один файл. Печатает на локальный принтер напрямую через GDI, Python и SumatraPDF не нужны. Настройки — `labeler.ini` рядом с exe.
  - **Рабочая копия живёт на `priemka`**: `C:\Users\Admin\Desktop\labeler.exe` (по сети — `\\priemka\Users\Admin\Desktop\labeler.exe`, по SSH — `Admin@priemka`), рядом `labeler.ini`. Именно этот exe печатает этикетки.
  - **После каждой новой фичи в labeler — пересобрать `./labeler/build.sh` и перезалить `labeler/labeler.exe` на `priemka`.** Без перезаливки на рабочем месте останется старая версия. Если labeler запущен (висит в трее) — сначала закрыть его: `ssh Admin@priemka "taskkill /IM labeler.exe /F"`, потом `Copy-Item labeler\labeler.exe \\priemka\Users\Admin\Desktop\labeler.exe -Force`.
- **Heartbeat** раз в 60 секунд пингует `VTIHUB_HEARTBEAT_URL`; статус-индикатор в Web App читает `WORKER_URL` (константа в `web/ticket_app.js` и URL воркера в `.env` должны указывать на один воркер).

## Типовые проблемы

- **`409 Conflict` при старте** — с этим токеном уже работает другой экземпляр. Остановить его; два поллинга одновременно невозможны.
- **«❌ Принтер не настроен»** — пустой `VTIHUB_PRINTER` и не передан `--print`.
- **«не найден SumatraPDF или PDFXCview»** — проверить `VTIHUB_SUMATRA_PATH` и что exe реально существует.
- **Этикетка с полями, обрезана или уехала** — драйвер принтера: выставить 57×40 мм, Actual size, без «Fit to page».
- **Пустая или бледная этикетка** — калибровка зазора/бумаги на принтере, неверный размер носителя.
- **`База данных не найдена`** — UNC-путь недоступен с этой машины, нет прав на шару или неверный `VTIHUB_DB`. Бот ретраит с растущей задержкой (до 100 попыток).
- **Старые заявки не публикуются** — при первом запуске без файла состояния `last_id` берётся равным максимальному ID в базе. Это защита от спама старыми кейсами, а не баг.
- **Тестовый запуск «съел» заявки** — мониторинг двигает `last_id` даже без канала. Для отладки задавать отдельные `VTIHUB_STATE_DIR` и `VTIHUB_CACHE_DIR`.
- **«Файл памяти поврежден»** — не совпал hash в `last_processed_id_*.json`. Удалить файл (бот начнёт с текущего максимума) или синхронизировать `VTIHUB_STATE_SECRET`.
- **Статус бота «не в сети» в Web App** — не доходит heartbeat до воркера или `WORKER_URL` в `web/ticket_app.js` не совпадает с реальным воркером.
- **labeler: «драйвер отклонил бумагу 57x40 мм»** — в драйвере принтера нет такой формы; создать её в свойствах печати или использовать режим, где драйвер принимает `DMPAPER_USER`.
- **labeler: «принтер не принял задание»** — принтер выключен, офлайн или выбран не тот; проверить `--list-printers` и тестовую страницу Windows.
- **labeler: пустой список принтеров** — нет локальных принтеров (утилита показывает только `PRINTER_ENUM_LOCAL`), сетевые шары не подхватываются.
- **TSPL-этикетка вышла чёрным фоном** — перепутана полярность `BITMAP` (на 2120TL `0` = чёрная точка, `1` = белая); данные должны быть инвертированы, см. `labeler/tspl.c`.
- **TSPL-этикетка съехала/не отрезается** — не совпал `GAP`/`SIZE` в `labeler/tspl.c` (сейчас 57×40 мм, зазор 2 мм) или калибровка принтера.
- **labeler: ошибка «не удалось записать TSPL-файл»** — проверить путь/права на временный `.prn`.
- **После очистки `pdf_cache` старые `.prn`-заявки всё равно печатаются** — файл скачивается из Telegram по документу; старые PDF-заявки без `.json` печатаются через SumatraPDF (PDF тоже скачивается из Telegram), а если сообщение удалено — печать невозможна.

## Коммиты

Стиль — Conventional Commits, тема на русском:

```
chore: выделить конфиг и доступ к БД
refactor: убрать дубли caption и обработки пачки заявок
fix: экранировать пользовательский ввод в caption
feat: читать настройки из .env
```

Один логический шаг — один коммит. Перед пушем убедиться, что рабочее дерево не содержит секретов и PDF.
