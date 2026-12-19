"""Ticket text, keyboard and delivery helpers shared by all handlers."""

from __future__ import annotations

import asyncio
import logging
import os
import sqlite3
from datetime import datetime
from pathlib import Path

from aiogram import Bot
from aiogram.types import FSInputFile, InlineKeyboardButton, InlineKeyboardMarkup

from . import label
from .formatting import escape_html, format_phone_number, get_phone_hashtag
from .printing import LabelPayload, save_label_payload, write_tspl_job

logger = logging.getLogger(__name__)


async def prepare_ticket_document(
    cache_dir: Path,
    stem: str,
    payload: LabelPayload,
    labeler_path: str,
) -> str | None:
    """Сгенерировать файл заявки: TSPL-задание (.prn), а без labeler.exe — PDF."""
    cache_dir.mkdir(parents=True, exist_ok=True)
    prn_path = os.path.join(cache_dir, f"{stem}.prn")
    if await write_tspl_job(labeler_path, payload, prn_path):
        return prn_path

    pdf_path = os.path.join(cache_dir, f"{stem}.pdf")
    logger.info("Генерация PDF для %s...", payload.operator_name)
    result = await asyncio.to_thread(
        label.create_label,
        filename=pdf_path,
        operator_name=payload.operator_name,
        phone=payload.phone,
        time_str=payload.time_str,
        description=payload.description,
    )
    if not result or not os.path.exists(result):
        return None
    save_label_payload(result, payload)
    return result


def build_keyboard() -> InlineKeyboardMarkup:
    return InlineKeyboardMarkup(
        inline_keyboard=[
            [
                InlineKeyboardButton(text="🖨️ x1", callback_data="print_ticket:1"),
                InlineKeyboardButton(text="🖨️ x2", callback_data="print_ticket:2"),
                InlineKeyboardButton(text="🖨️ x3", callback_data="print_ticket:3"),
            ]
        ]
    )


def build_caption(
    *,
    title: str,
    operator_name: str,
    time_str: str,
    phone: str,
    description: str,
    hashtag: str = "",
) -> str:
    hashtag_line = f"\n\n{hashtag}" if hashtag else ""
    return (
        f"✅ <b>{escape_html(title)}</b>\n\n"
        f"👤 Отправил(а): {escape_html(operator_name)}\n"
        f"🕒 Время: {time_str}\n"
        f"--- Детали заявки ---\n"
        f"📞 Телефон: <code>{escape_html(phone)}</code>\n"
        f"📝 Описание: {escape_html(description)}"
        f"{hashtag_line}"
    )


async def send_ticket(
    bot: Bot,
    chat_id: str | int,
    pdf_path: str,
    *,
    caption: str,
    keyboard: InlineKeyboardMarkup | None = None,
    document=None,
):
    """Send a ticket document, reusing a Telegram file_id when provided."""
    return await bot.send_document(
        chat_id=chat_id,
        document=document if document is not None else FSInputFile(pdf_path),
        caption=caption,
        reply_markup=keyboard,
    )


def _db_operator_name(case_data: sqlite3.Row) -> str:
    fellow_nickname = case_data["fellow_nickname"]
    fellow_name = case_data["fellow_name"]
    submitter_id = case_data["fellow"]

    if fellow_nickname:
        return fellow_nickname
    if fellow_name:
        return fellow_name
    if submitter_id:
        return f"ID сотрудника: {submitter_id}"
    return "Сотрудник из БД"


def _db_formatted_time(case_data: sqlite3.Row) -> str:
    ts = case_data["date_input"]
    if not ts:
        return "Неизвестно"
    try:
        return datetime.fromtimestamp(ts).strftime("%Y-%m-%d %H:%M")
    except Exception:
        return str(ts)


def _db_description(case_data: sqlite3.Row) -> str:
    parts: list[str] = []
    if case_data["type"]:
        parts.append(case_data["type"])
    if case_data["manufacturer"]:
        parts.append(case_data["manufacturer"])
    if case_data["model"]:
        parts.append(case_data["model"])
    if case_data["serial"]:
        parts.append(f"(S/N: {case_data['serial']})")

    device_model = " ".join(filter(None, parts)).strip() or "Модель не указана"
    issue_desc = case_data["reason"] or "Неисправность не указана"
    description = f"{device_model}. {issue_desc}"

    accessories = case_data["equipment"]
    if accessories:
        description += f". Комплект: {accessories}"
    return description


async def process_and_send_db_case(
    case_data: sqlite3.Row,
    bot: Bot,
    cache_dir: Path,
    channel_id: str = "",
    labeler_path: str = "",
) -> None:
    """Generate a ticket file for a DB case and publish it to the channel (if configured)."""
    case_id = case_data["primkey_case"]
    logger.info("--- НАЧАЛО ОБРАБОТКИ ЗАЯВКИ ИЗ БД (ID: %s) ---", case_id)

    operator_name = _db_operator_name(case_data)
    formatted_time = _db_formatted_time(case_data)

    raw_phone_db = case_data["phone"] if case_data["phone"] else case_data["dp_phone"]
    raw_phone_str = str(raw_phone_db) if raw_phone_db is not None else "N/A"
    formatted_phone = format_phone_number(raw_phone_str)
    description = _db_description(case_data)
    payload = LabelPayload(
        phone=formatted_phone,
        operator_name=operator_name,
        time_str=formatted_time,
        description=description,
    )

    stem = f"ticket_db_{case_id}_{datetime.now().strftime('%H%M%S')}"
    document_path = await prepare_ticket_document(cache_dir, stem, payload, labeler_path)

    if not document_path:
        logger.error("❌ Ошибка: файл для заявки из БД (ID: %s) не был создан.", case_id)
        return

    if not channel_id:
        logger.info("Файл заявки сгенерирован (%s), но channel_id не указан.", document_path)
        return

    caption = build_caption(
        title=f"Новая заявка из БД (№ {case_data['case_number'] or case_id})",
        operator_name=operator_name,
        time_str=formatted_time,
        phone=formatted_phone,
        description=description,
        hashtag=get_phone_hashtag(raw_phone_str),
    ) + "\n^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^"

    try:
        await send_ticket(
            bot, channel_id, document_path, caption=caption, keyboard=build_keyboard()
        )
        logger.info("Успешно отправлено в канал %s (Заявка ID: %s)", channel_id, case_id)
    except Exception as e:
        logger.error("Ошибка при отправке в канал %s: %s", channel_id, e)

    logger.info("--- КОНЕЦ ОБРАБОТКИ ЗАЯВКИ (ID: %s) ---", case_id)
