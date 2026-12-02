"""Print handler: sends cached PDF to a local printer via PDFXCview."""

from __future__ import annotations

import asyncio
import logging
import os
from pathlib import Path

from aiogram import Bot, F
from aiogram.exceptions import TelegramBadRequest
from aiogram.types import CallbackQuery, Message

logger = logging.getLogger(__name__)

PRINT_TIMEOUT = 15.0


def _copies_from_callback(data: str) -> int:
    if ":" not in data:
        return 1
    try:
        return max(1, int(data.split(":", 1)[1]))
    except (IndexError, ValueError):
        return 1


async def _run_print(cached_pdf_path: str, copies: int, printer_name: str) -> None:
    for i in range(copies):
        logger.info("Печать %s/%s: %s", i + 1, copies, cached_pdf_path)
        process = await asyncio.create_subprocess_exec(
            "PDFXCview",
            "/printto:pages=1",
            printer_name,
            cached_pdf_path,
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
        )
        try:
            await asyncio.wait_for(process.communicate(), timeout=PRINT_TIMEOUT)
        except asyncio.TimeoutError:
            try:
                process.kill()
            except Exception:
                pass
        if copies > 1 and i < copies - 1:
            await asyncio.sleep(1)


async def _delete_status_message(temp_msg: Message | None) -> None:
    if not temp_msg:
        return
    try:
        # Сначала меняем текст, чтобы сбросить эмодзи в кеше клиента.
        await temp_msg.edit_text("✅ Готово!")
        await asyncio.sleep(0.5)
        await temp_msg.delete()
    except TelegramBadRequest as e:
        logger.debug("Сообщение уже отсутствует при удалении: %s", e)
    except Exception as e:
        logger.error("Не удалось удалить сервисное сообщение %s: %s", temp_msg.message_id, e)


def register_print_handler(dp, printer_name: str, cache_dir: Path) -> None:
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

        try:
            if not os.path.exists(cached_pdf_path):
                await bot.download(document, destination=cached_pdf_path)
                logger.info("Файл %s загружен в кеш.", file_name)

            await _run_print(cached_pdf_path, copies, printer_name)
        except Exception as e:
            logger.error("Ошибка печати: %s", e)
            await bot.send_message(user_id, "❌ Ошибка при отправке на принтер.")
        finally:
            await _delete_status_message(temp_msg)
