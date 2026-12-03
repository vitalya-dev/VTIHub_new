"""Print handler: sends a cached PDF to a Windows printer or SMB-shared queue."""

from __future__ import annotations

import asyncio
import logging
import os
import shutil
from pathlib import Path

from aiogram import Bot, F
from aiogram.exceptions import TelegramBadRequest
from aiogram.types import CallbackQuery, Message

logger = logging.getLogger(__name__)

PRINT_TIMEOUT = 30.0
MAX_COPIES = 10
# Общий лок на все отправки: бот и оффлайн-сервер не должны печатать одновременно.
PRINT_LOCK = asyncio.Lock()

SUMATRA_CANDIDATES = (
    r"C:\Program Files\SumatraPDF\SumatraPDF.exe",
    r"C:\Program Files (x86)\SumatraPDF\SumatraPDF.exe",
    os.path.expandvars(r"%LOCALAPPDATA%\SumatraPDF\SumatraPDF.exe"),
)


class PrintError(RuntimeError):
    """Raised when the PDF could not be sent to the printer."""


def _copies_from_callback(data: str) -> int:
    if ":" not in data:
        return 1
    try:
        return min(MAX_COPIES, max(1, int(data.split(":", 1)[1])))
    except (IndexError, ValueError):
        return 1


def _find_sumatra(explicit_path: str = "") -> str | None:
    if explicit_path and Path(explicit_path).is_file():
        return explicit_path
    for candidate in SUMATRA_CANDIDATES:
        if candidate and Path(candidate).is_file():
            return candidate
    return shutil.which("SumatraPDF") or shutil.which("SumatraPDF.exe")


async def _run_command(command: list[str]) -> None:
    process = await asyncio.create_subprocess_exec(
        *command,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    try:
        _, stderr = await asyncio.wait_for(process.communicate(), timeout=PRINT_TIMEOUT)
    except asyncio.TimeoutError:
        try:
            process.kill()
        except Exception:
            pass
        raise PrintError(f"таймаут печати ({PRINT_TIMEOUT:.0f} с)")

    if process.returncode != 0:
        details = stderr.decode(errors="replace").strip()
        raise PrintError(f"код выхода {process.returncode}: {details[:300]}")


async def _print_with_sumatra(sumatra: str, printer: str, pdf_path: str, copies: int) -> None:
    await _run_command(
        [
            sumatra,
            "-print-to",
            printer,
            "-silent",
            "-print-settings",
            # disable-auto-rotation: Sumatra по умолчанию крутит широкую страницу
            # на 90°, из-за чего этикетка 57×40 печатается «книжно».
            # noscale: печать 1:1 без перемасштабирования — иначе драйвер
            # подгоняет страницу под область печати и шрифты «мылятся».
            # dpi=203: разрешение термопринтера (точка печати), это убирает
            # сглаживание при выводе вектора в растр.
            # paper=57mm x 40mm: фиксируем точный размер страницы этикетки.
            # monochrome: принтер термослужит только чёрный.
            f"{copies}x,noscale,disable-auto-rotation,dpi=203,paper=57mm x 40mm,monochrome",
            pdf_path,
        ]
    )


async def _print_with_pdfxview(printer: str, pdf_path: str, copies: int) -> None:
    for _ in range(copies):
        await _run_command(["PDFXCview", "/printto:pages=1", printer, pdf_path])


async def print_pdf(pdf_path: str, copies: int, printer: str, sumatra_path: str = "") -> None:
    sumatra = _find_sumatra(sumatra_path)
    if sumatra:
        logger.info("Печать через SumatraPDF: %s x%s", pdf_path, copies)
        await _print_with_sumatra(sumatra, printer, pdf_path, copies)
        return

    if shutil.which("PDFXCview"):
        logger.info("Печать через PDFXCview: %s x%s", pdf_path, copies)
        await _print_with_pdfxview(printer, pdf_path, copies)
        return

    raise PrintError("не найден SumatraPDF или PDFXCview")


async def _finish_status(temp_msg: Message | None, success: bool) -> None:
    if not temp_msg:
        return
    try:
        await temp_msg.edit_text("✅ Готово!" if success else "❌ Ошибка печати")
        await asyncio.sleep(0.5)
        await temp_msg.delete()
    except TelegramBadRequest as e:
        logger.debug("Сообщение уже отсутствует при удалении: %s", e)
    except Exception as e:
        logger.error("Не удалось удалить сервисное сообщение %s: %s", temp_msg.message_id, e)


def register_print_handler(dp, printer_name: str, cache_dir: Path, sumatra_path: str = "") -> None:
    @dp.callback_query(F.data.startswith("print_ticket"))
    async def print_ticket_handler(callback: CallbackQuery, bot: Bot):
        if not callback.data:
            return

        user_id = callback.from_user.id
        copies = _copies_from_callback(callback.data)

        try:
            await callback.answer(f"Печать: {copies} шт. 🖨️")
        except TelegramBadRequest:
            logger.warning("Клик от %s устарел.", user_id)
        except Exception as e:
            logger.error("Не удалось ответить на callback: %s", e)

        if not callback.message or not isinstance(callback.message, Message):
            return

        document = callback.message.document
        if not document:
            await bot.send_message(user_id, "❌ Документ не найден.")
            return

        if not printer_name:
            await bot.send_message(user_id, "❌ Принтер не настроен.")
            return

        temp_msg: Message | None = None
        try:
            temp_msg = await bot.send_message(user_id, "⌛ Печать...")
        except Exception as e:
            logger.warning("Не удалось отправить статусное сообщение пользователю %s: %s", user_id, e)

        # Никогда не доверяем имени файла из Telegram: только basename внутри кэша.
        file_name = os.path.basename(document.file_name or f"ticket_{document.file_id}.pdf")
        cached_pdf_path = os.path.abspath(os.path.join(cache_dir, file_name))

        success = False
        try:
            if not os.path.exists(cached_pdf_path):
                await bot.download(document, destination=cached_pdf_path)
                logger.info("Файл %s загружен в кеш.", file_name)

            async with PRINT_LOCK:
                await print_pdf(cached_pdf_path, copies, printer_name, sumatra_path)
            success = True
        except PrintError as e:
            logger.error("Ошибка печати %s: %s", file_name, e)
            await bot.send_message(user_id, "❌ Не удалось напечатать. Проверьте принтер.")
        except Exception as e:
            logger.error("Ошибка печати: %s", e, exc_info=True)
            await bot.send_message(user_id, "❌ Ошибка при отправке на принтер.")
        finally:
            await _finish_status(temp_msg, success)
