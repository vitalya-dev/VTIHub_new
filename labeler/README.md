# labeler — оффлайн-печать этикеток на C

Нативное Win32-приложение для печати этикеток 57×40 мм без Python, браузера и
интернета. Один `.exe`: шрифт Terminus, QR-генератор и весь код внутри.

## Зачем

`python VTIHubBot.py --offline` требует Python, aiohttp, ReportLab и SumatraPDF.
`labeler.exe` печатает напрямую через GDI: запуск мгновенный, зависимостей нет.
Python-режим остаётся как есть — это отдельный инструмент для рабочего ПК,
к которому подключён принтер.

## Сборка

Нужен MinGW-w64 (`pacman -S mingw-w64-gcc` на Arch, либо MSYS2 на Windows).

```bash
./labeler/build.sh          # → labeler/labeler.exe
./labeler/build.sh clean    # удалить артефакты
```

Сборка кросс-компилятором с Linux даёт рабочий exe для Windows x64.

## Использование

```
labeler.exe                      открыть окно
labeler.exe --print-test         тестовая этикетка на принтер по умолчанию
labeler.exe --preview out.bmp    отрисовать этикетку в BMP без принтера
labeler.exe --printer "TSC TE200"
labeler.exe --phone 89991234567 --model "Lenovo IdeaPad 5" --issue "Не включается"
labeler.exe --dpi 203            DPI для --preview
```

Принтер выбирается в окне из списка локальных и запоминается в `labeler.ini`
рядом с exe. Если файла нет — берётся принтер по умолчанию.

## Клавиатура

Мышь не нужна: `Tab`/`Shift+Tab` ходят по полям, `Enter` печатает.

```
Tab / Shift+Tab   следующее / предыдущее поле
Enter             печать x1 из любого поля
Shift+Enter       перенос строки в «Характере неисправности»
Enter на кнопке   нажать эту кнопку (печать x2/x3, +БП и т.п.)
Alt+Down          открыть список принтеров
```

Порядок Tab: принтер → телефон → модель → неисправность → комплектация →
+БП/+Сумка/+Кабель/+Мышь → печать x1/x2/x3 → принтер.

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
