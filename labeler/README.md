# labeler — оффлайн-печать этикеток на C

Нативное Win32-приложение для печати этикеток 57×40 мм без Python, браузера и
интернета. Один `.exe`: шрифт Terminus, QR-генератор и весь код внутри.

## Зачем

`python VTIHubBot.py --offline` требует Python, aiohttp, ReportLab и SumatraPDF.
`labeler.exe` печатает напрямую через GDI: запуск мгновенный, зависимостей нет.
Python-режим остаётся как есть — это отдельный инструмент для рабочего ПК,
к которому подключён принтер.

## Сборка

Нужен MinGW-w64 с `x86_64-w64-mingw32-gcc` и `windres`:

- **Windows**: готовый WinLibs MinGW-w64 (x86_64, UCRT, POSIX threads, SEH) —
  <https://winlibs.com/> (архив распаковать, например, в `C:\Tools\mingw64`);
  либо MSYS2: `pacman -S mingw-w64-gcc`.
- **Linux**: `pacman -S mingw-w64-gcc` на Arch или пакет
  `gcc-mingw-w64-x86-64` в Debian/Ubuntu.

На рабочем ПК компилятор уже лежит в `C:\Tools\mingw64`. Если `bin` не в
`PATH`, добавьте его перед сборкой (PowerShell):

```powershell
$env:PATH = "C:\Tools\mingw64\bin;$env:PATH"
& "C:\Program Files\Git\bin\bash.exe" labeler/build.sh
```

Либо из Git Bash / Linux:

```bash
./labeler/build.sh          # → labeler/labeler.exe
./labeler/build.sh clean    # удалить артефакты
```

Проверить компилятор: `x86_64-w64-mingw32-gcc --version`. Предупреждение
линкера `.rsrc merge failure: multiple non-default manifests` при сборке
ожидаемо — exe собирается корректно с нашим манифестом.

Сборка кросс-компилятором с Linux даёт рабочий exe для Windows x64.

## Использование

```
labeler.exe                      открыть окно
labeler.exe --print-test         тестовая этикетка на принтер по умолчанию
labeler.exe --preview out.bmp    отрисовать этикетку в BMP без принтера
labeler.exe --printer "TSC TE200"
labeler.exe --phone 89991234567 --client "Иван" --model "Lenovo IdeaPad 5" --issue "Не включается"
labeler.exe --dpi 203            DPI для --preview
labeler.exe --hidden             запустить свёрнутым в трей (режим автозагрузки)
labeler.exe --install-autostart  прописать себя в HKCU\...\Run с --hidden
labeler.exe --remove-autostart   убрать из автозагрузки
```

Принтер в окне не выбирается: он берётся из `labeler.ini` рядом с exe. Если
файла или ключа нет — используется принтер по умолчанию из Windows. Имя
принтера показывается в строке статуса окна. Переопределить для одного запуска
или `--print-test` можно через `--printer "Имя"`.

```ini
[printer]
name=Мой принтер

[hotkey]
combo=win+`
```

## Клавиатура

Мышь не нужна: `Tab`/`Shift+Tab` ходят по полям, `Enter` печатает.

```
Tab / Shift+Tab   следующее / предыдущее поле
Enter             печать одной этикетки из любого поля
Shift+Enter       перенос строки в «Характере неисправности»
```

Порядок Tab: телефон → имя клиента → модель → неисправность →
комплектация.
Кнопок в окне нет; те же подсказки выведены под полями, над строкой статуса.

## Горячая клавиша и трей

Форма вызывается глобальной комбинацией из любой программы: `labeler.exe`
работает в трее и слушает `RegisterHotKey`.

```
labeler.exe --install-autostart   # автозагрузка (HKCU\...\Run + --hidden)
labeler.exe --remove-autostart
```

После установки автозагрузки достаточно перезайти в Windows — форма будет
открываться по ``win+` `` (Win и клавиша с `ё`/`~`). Комбинация задаётся в
`labeler.ini` рядом с exe:

```
[hotkey]
combo=win+`
```

Подходят `ctrl+alt+l`, `ctrl+shift+F2`, `alt+space`; `none` отключает хоткей.
Модификатор обязателен — без него перехватывалось бы обычное нажатие.
Занятую комбинацию `RegisterHotKey` не отдаст: в статусе появится ошибка,
нужно выбрать другую.

- Нажатие показывает окно поверх остальных; при появлении из трея курсор
  встаёт в «Телефон» с выделением текста — можно сразу набирать номер.
- В режиме `--hidden` крестик прячет окно в трей, а не закрывает программу,
  иначе хоткей перестал бы работать. Выход — правый клик по иконке → «Выход».
- Повторный запуск exe не открывает второе окно, а показывает уже запущенное
  (именованный мьютекс + `FindWindow`).

## Как печатается

1. `DEVMODE` с бумагой `DMPAPER_USER` 57×40 мм и масштабом 100%.
2. `CreateDCW("WINSPOOL", printer, ...)` — контекст устройства.
3. `StartDoc` → на каждую копию `StartPage` → `label_draw` → `EndPage` → `EndDoc`.

Ни PDF, ни SumatraPDF, ни временных файлов. Ошибки драйвера показываются
текстом, а не маскируются под успех.

## Проверка вёрстки без принтера

```bash
./labeler/labeler.exe --preview /tmp/label.bmp
convert /tmp/label.bmp /tmp/label.png     # или открыть любым просмотрщиком
```

Геометрия и кегли перенесены из `vtihub/label.py`, поэтому превью можно
сравнивать с `test_label.pdf` (рендер: `pdftoppm -r 203 -png test_label.pdf`).

## Структура

```
main.c       WinMain, аргументы, окно, поток печати
ui.c         контролы и раскладка
label.c      геометрия и отрисовка этикетки (GDI)
printer.c    DEVMODE, список принтеров, StartDoc/EndDoc
preview.c    рендер в BMP для проверки
config.c     labeler.ini
phone.c      валидация и форматирование телефона
qrcodegen.c  QR-код (Project Nayuki, MIT)
labeler.ico  иконка окна и exe
```

## Ограничения

- Печать идёт через драйвер принтера: если в драйвере не выставлен размер
  57×40 мм и масштаб 100%, этикетка может «поехать». Приложение выставляет
  размер само, но драйвер вправе его проигнорировать.
- Прямая печать RAW (TSPL/ESC-POS) пока не реализована — это возможная фаза 2,
  если GDI даст «мыло» или сдвиг.
