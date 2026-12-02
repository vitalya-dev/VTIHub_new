# AGENTS.md

Инструкции для AI-агентов и людей, которые работают с этим репозиторием.

## Что это

Telegram-бот приёмки техники (`@VTIHubBot`) + мини-приложение (Telegram Web App) для оформления заявок.

- Бот принимает данные из Web App, генерирует PDF-этикетку 57×40 мм с QR-кодом, отправляет её пользователю и (опционально) в общий канал.
- Отдельная фоновая задача следит за внешней SQLite-базой заявок и публикует новые кейсы в канал.
- Кнопки `🖨️ x1/x2/x3` печатают этикетку локально через `PDFXCview` (Windows).
- Фронтенд (`web/ticket_app.html/css/js`) раздаётся через GitHub Pages: <https://vitalya-dev.github.io/VTIHub_new/web/ticket_app.html>.

## Структура

```
VTIHubBot.py            тонкая точка входа: asyncio.run(main())
web/
  ticket_app.html       разметка Web App
  ticket_app.css        стили
  ticket_app.js         форма, история в localStorage, статус бота
vtihub/
  config.py             Settings + argparse + .env/env
  db.py                 read-only доступ к внешней SQLite
  state.py              last_processed_id с hash-защитой
  formatting.py         телефон, хештеги, escape_html
  tickets.py            caption, клавиатура, отправка, обработка кейса из БД
  label.py              генерация PDF (ReportLab + QR)
  printing.py           печать через PDFXCview
  heartbeat.py          пинг Cloudflare Worker раз в 60 секунд
  watcher.py            мониторинг SQLite и публикация новых кейсов
  handlers.py           /start, текст, web_app_data
  app.py                dispatcher, startup/shutdown, retry, очистка кэша
  assets/
    consola.ttf         шрифт этикетки
    consolab.ttf        жирный шрифт этикетки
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
```

Запуск:

```bash
python VTIHubBot.py                 # всё из .env
python VTIHubBot.py --db ""         # без мониторинга БД (отладка Web App)
```

Приоритет настроек: **CLI > переменные окружения > `.env` > дефолты**.

Без `--channel`/`VTIHUB_CHANNEL` кейсы из БД только генерируют PDF и никуда не отправляются. Без `--print` печать отвечает «принтер не настроен».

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
- Печать идёт через Windows-спулер: SumatraPDF (`-print-to`), fallback — PDFXCview. `returncode` проверяется, ошибка не маскируется под успех.

## Проверка перед коммитом

```bash
venv/bin/python -m compileall -q VTIHubBot.py vtihub
venv/bin/python -c "from vtihub.app import build_dispatcher; from vtihub.config import load_settings; build_dispatcher(load_settings(['--token','test']))"
venv/bin/python -m vtihub.label   # создаст test_label.pdf (артефакт, игнорируется git)
node --check web/ticket_app.js
```

Автотестов пока нет. Для изменений в БД/watcher можно поднять временную SQLite (см. историю коммитов) и прогнать `monitor_database` с фейковым ботом.

## Деплой

- **Фронтенд**: пуш в `master` → GitHub Pages пересобирается автоматически. Проверка:
  `curl -I https://vitalya-dev.github.io/VTIHub_new/web/ticket_app.css` (должно быть 200).
  Если в Telegram виден старый UI — это кэш webview; помогает повторное открытие, либо `?v=N` в `VTIHUB_WEB_APP_URL`.
- **Бот**: запускается вручную/службой на рабочей машине с Windows (нужен `PDFXCview` для печати). После `git pull` — перезапуск.
- **Печать**: принтер TSC/Xprinter расшарен по Samba (`\\server\printer`). Нужен SumatraPDF, его путь берётся из `VTIHUB_SUMATRA_PATH` или стандартных папок; при отсутствии используется PDFXCview. В драйвере принтера один раз выставить бумагу 57×40 мм, масштаб 100% (Actual size) и зазор ролика (обычно 2 мм).
- **Heartbeat** раз в 60 секунд пингует `VTIHUB_HEARTBEAT_URL`; статус-индикатор в Web App читает `WORKER_URL` (константа в `web/ticket_app.js` и URL воркера в `.env` должны указывать на один воркер).

## Коммиты

Стиль — Conventional Commits, тема на русском:

```
chore: выделить конфиг и доступ к БД
refactor: убрать дубли caption и обработки пачки заявок
fix: экранировать пользовательский ввод в caption
feat: читать настройки из .env
```

Один логический шаг — один коммит. Перед пушем убедиться, что рабочее дерево не содержит секретов и PDF.
