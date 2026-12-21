#!/usr/bin/env bash
# Кросс-сборка acter.exe (MinGW-w64). Запуск из любого места:
#   ./acter/build.sh
set -euo pipefail

cd "$(dirname "$0")"

CC=${CC:-x86_64-w64-mingw32-gcc}
# MSYS2 ставит windres с префиксом, winlibs — без. Пробуем оба варианта.
WINDRES=${WINDRES:-${CC%gcc}windres}
FONTS_DIR=../vtihub/assets
ICON=../labeler/labeler.ico
BUILD=build

if [[ "${1:-}" == "clean" ]]; then
	rm -rf "$BUILD" acter.exe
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
cp acter.manifest "$BUILD/"
cp "$ICON" "$BUILD/acter.ico"

# Шрифты и манифест кладём в exe, чтобы получить один файл без зависимостей.
# Предупреждение линкера про multiple non-default manifests ожидаемо.
cat >"$BUILD/resources.rc" <<'EOF'
1 RCDATA "TerminusTTF-Regular.ttf"
2 RCDATA "TerminusTTF-Bold.ttf"
1 ICON "acter.ico"
1 24 "acter.manifest"
EOF

(
	cd "$BUILD"
	"$WINDRES" -i resources.rc -o resources.o
)

"$CC" -O2 -municode -mwindows -DUNICODE -D_UNICODE -Wall -Wextra \
	-o acter.exe \
	main.c ui.c receipt.c printer.c preview.c config.c \
	"$BUILD/resources.o" \
	-lgdi32 -lwinspool -lshell32 -lcomctl32 -static -s

ls -lh acter.exe
echo "Готово: $(pwd)/acter.exe"
