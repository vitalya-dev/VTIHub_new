"""Telegram message handlers: /start and Web App form submissions."""

from __future__ import annotations

import asyncio
import json
import logging
import os
from datetime import datetime

from aiogram import Bot, F
from aiogram.filters import CommandStart
from aiogram.types import (
    BufferedInputFile,
    FSInputFile,
    KeyboardButton,
    Message,
    ReplyKeyboardMarkup,
    WebAppInfo,
)

from .acts import (
    ActError,
    act_to_json_bytes,
    build_act_caption,
    build_act_keyboard,
    parse_act_payload,
    save_act_to_db,
)
from .config import Settings
from .formatting import escape_html, format_phone_number, get_phone_hashtag
from .printing import LabelPayload
from .tickets import build_caption, build_keyboard, prepare_ticket_document, send_ticket

logger = logging.getLogger(__name__)


async def _delete_status_message(status_msg: Message) -> None:
    try:
        await status_msg.delete()
    except Exception:
        pass


def register_handlers(dp, settings: Settings) -> None:
    @dp.message(CommandStart())
    async def cmd_start(message: Message):
        web_app_btn = KeyboardButton(
            text="📄 Новая Заявка",
            web_app=WebAppInfo(url=settings.web_app_url),
        )
        act_app_btn = KeyboardButton(
            text="🧾 Акт выполненных работ",
            web_app=WebAppInfo(url=settings.act_app_url),
        )
        keyboard = ReplyKeyboardMarkup(
            keyboard=[[web_app_btn], [act_app_btn]], resize_keyboard=True
        )
        await message.answer("🐶", reply_markup=keyboard)

    @dp.message(F.text)
    async def handle_plain_text(message: Message):
        await cmd_start(message)

    @dp.message(F.web_app_data)
    async def web_app_data_handler(message: Message, bot: Bot):
        try:
            await message.delete()
        except Exception as e:
            logger.warning("Failed to delete web_app_data system message: %s", e)

        if not message.web_app_data or not message.from_user:
            await message.answer("❌ Ошибка: не удалось получить данные формы.")
            return

        status_msg = await message.answer("<i>Обрабатываю данные и генерирую тикет... 🖨️</i>")

        try:
            parsed_data = json.loads(message.web_app_data.data)
            user = message.from_user
            operator_name = (
                f"@{user.username}" if user.username else (user.first_name or "Неизвестный оператор")
            )

            if parsed_data.get("app_origin") == "act":
                try:
                    act = parse_act_payload(parsed_data)
                except ActError as e:
                    await message.answer(f"❌ {escape_html(str(e))}")
                    return
                caption = build_act_caption(act, operator_name)
                saved = await save_act_to_db(
                    settings.acts_url,
                    act,
                    user.id,
                    operator_name,
                )
                if saved:
                    logger.info(
                        "Акт сохранён в базу: %s, позиций: %s",
                        act.date,
                        len(act.items),
                    )
                stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
                document = BufferedInputFile(
                    act_to_json_bytes(act), filename=f"act_{stamp}.json"
                )
                await message.answer_document(
                    document=document,
                    caption=caption,
                    reply_markup=build_act_keyboard(),
                    disable_web_page_preview=True,
                )
                return

            raw_phone = parsed_data.get("phone", "N/A")
            formatted_phone = format_phone_number(raw_phone)
            description = parsed_data.get("description", "Нет описания")

            current_time = datetime.now().strftime("%Y-%m-%d %H:%M")
            stamp = datetime.now().strftime("%H%M%S")
            payload = LabelPayload(
                phone=formatted_phone,
                operator_name=operator_name,
                time_str=current_time,
                description=description,
            )

            document_path = await prepare_ticket_document(
                settings.cache_dir,
                f"ticket_{user.id}_{stamp}",
                payload,
                settings.labeler_path,
            )
            if not document_path:
                await message.answer("❌ Ошибка при создании файла заявки.")
                return
            logger.info("Файл заявки для %s: %s", operator_name, document_path)

            caption = build_caption(
                title="Заявка создана!",
                operator_name=operator_name,
                time_str=current_time,
                phone=formatted_phone,
                description=description,
                hashtag=get_phone_hashtag(raw_phone),
            )
            keyboard = build_keyboard()

            reusable_file_id = None
            channel_link = ""

            if settings.channel_id:
                try:
                    sent_msg = await send_ticket(
                        bot,
                        settings.channel_id,
                        document_path,
                        caption=caption + "\n^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^",
                        keyboard=keyboard,
                    )
                    if sent_msg.document:
                        reusable_file_id = sent_msg.document.file_id
                    if str(settings.channel_id).startswith("-100"):
                        clean_channel_id = str(settings.channel_id)[4:]
                        channel_link = (
                            f"\n\n🔗 <a href='https://t.me/c/{clean_channel_id}/{sent_msg.message_id}'>"
                            "Посмотреть вашу заявку в канале</a>"
                        )
                except Exception as e:
                    logger.error("Failed to send to channel %s: %s", settings.channel_id, e)

            await message.answer_document(
                document=reusable_file_id if reusable_file_id else FSInputFile(document_path),
                caption=caption + channel_link,
                reply_markup=keyboard,
                disable_web_page_preview=True,
            )

        except Exception as e:
            logger.error("Error in web_app_data_handler: %s", e)
            await message.answer("❌ Произошла ошибка при обработке.")
        finally:
            await _delete_status_message(status_msg)
