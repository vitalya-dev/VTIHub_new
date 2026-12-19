#!/usr/bin/env bash
# Кросс-сборка labeler.exe (MinGW-w64). Запуск из любого места:
#   ./labeler/build.sh
set -euo pipefail

cd "$(dirname "$0")"

CC=${CC:-x86_64-w64-mingw32-gcc}
# MSYS2 ставит windres с префиксом, winlibs — без. Пробуем оба варианта.
WINDRES=${WINDRES:-${CC%gcc}windres}
FONTS_DIR=../vtihub/assets
BUILD=build

if [[ "${1:-}" == "clean" ]]; then
	rm -rf "$BUILD" labeler.exe
	echo "Очищено."
	exit 0
fi

command -v "$CC" >/dev/null || {
	echo "Не найден $CC. Установи: pacman -S mingw-w64-gcc" >&2
	exit 1
}

if ! command -v "$WINDRES" >/dev/null; then
	WINDRES=windres
fi
command -v "$WINDRES" >/dev/null || {
	echo "Не найден windres. Установи: pacman -S mingw-w64-binutils" >&2
	exit 1
}

mkdir -p "$BUILD"
cp "$FONTS_DIR/TerminusTTF-Regular.ttf" "$BUILD/"
cp "$FONTS_DIR/TerminusTTF-Bold.ttf" "$BUILD/"
cp labeler.manifest "$BUILD/"
cp labeler.ico "$BUILD/"

# Шрифты и манифест кладём в exe, чтобы получить один файл без зависимостей.
# GCC 16 дополнительно линкует свой default-manifest.o, поэтому ld пишет
# «.rsrc merge failure: multiple non-default manifests» (binutils bug 34362).
# Сборка при этом завершается успешно, а наш манифест попадает в exe.
cat >"$BUILD/resources.rc" <<'EOF'
1 RCDATA "TerminusTTF-Regular.ttf"
2 RCDATA "TerminusTTF-Bold.ttf"
1 ICON "labeler.ico"
1 24 "labeler.manifest"
EOF

(
	cd "$BUILD"
	"$WINDRES" -i resources.rc -o resources.o
)

"$CC" -O2 -municode -mwindows -DUNICODE -D_UNICODE -Wall -Wextra \
	-o labeler.exe \
	main.c ui.c label.c printer.c preview.c tspl.c config.c phone.c qrcodegen.c \
	"$BUILD/resources.o" \
	-lgdi32 -lwinspool -lshell32 -lcomctl32 -static -s

ls -lh labeler.exe
echo "Готово: $(pwd)/labeler.exe"
