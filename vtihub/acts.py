"""Акты выполненных работ: приём из Web App, печать через acter.exe.

Поля акта едут в сообщении JSON-документом ``act_*.json``, поэтому печать
не зависит от pdf_cache: при нажатии «Печать» файл скачивается из Telegram.
"""

from __future__ import annotations

import asyncio
import json
import logging
import os
import re

import aiohttp
from dataclasses import dataclass
from datetime import datetime

from aiogram import Bot, F
from aiogram.exceptions import TelegramBadRequest
from aiogram.types import (
    CallbackQuery,
    InlineKeyboardButton,
    InlineKeyboardMarkup,
    Message,
)

from .formatting import escape_html
from .printing import PRINT_LOCK

logger = logging.getLogger(__name__)

ACT_PRINT_TIMEOUT = 30.0
MAX_ACT_ITEMS = 64
MAX_ITEM_NAME_LEN = 150
MAX_QTY = 9999
MAX_PRICE_KOP = 100_000_000_000
_DATE_RE = re.compile(r"^\d{2}\.\d{2}\.\d{4} \d{2}:\d{2}$")


class ActError(ValueError):
    """Ошибка данных акта."""


class ActPrintError(RuntimeError):
    """Не удалось отправить акт на принтер."""


@dataclass(frozen=True)
class ActItem:
    name: str
    qty: int
    price_kop: int


@dataclass(frozen=True)
class Act:
    date: str
    items: tuple[ActItem, ...]

    @property
    def total_kop(self) -> int:
        return sum(item.qty * item.price_kop for item in self.items)


def format_money(kop: int) -> str:
    """845000 -> «8 250», 845050 -> «8 250.50»."""
    rub, frac = divmod(abs(kop), 100)
    sign = "-" if kop < 0 else ""
    rub_str = f"{rub:,}".replace(",", " ")
    if frac:
        return f"{sign}{rub_str}.{frac:02d}"
    return f"{sign}{rub_str}"


def _price_arg(kop: int) -> str:
    """Цена в формате, который принимает acter.exe (рубли, копейки через точку)."""
    rub, frac = divmod(kop, 100)
    if frac:
        return f"{rub}.{frac:02d}"
    return str(rub)


def parse_act_payload(data: dict) -> Act:
    """Разобрать JSON акта (из Web App или из прикреплённого документа)."""
    if not isinstance(data, dict):
        raise ActError("Некорректный файл акта.")
    raw_items = data.get("items")
    if not isinstance(raw_items, list) or not raw_items:
        raise ActError("Добавьте хотя бы одну позицию.")
    if len(raw_items) > MAX_ACT_ITEMS:
        raise ActError(f"Слишком много позиций (максимум {MAX_ACT_ITEMS}).")

    items: list[ActItem] = []
    for raw in raw_items:
        if not isinstance(raw, dict):
            raise ActError("Некорректная позиция.")
        name = " ".join(str(raw.get("name", "")).split())
        if not name:
            raise ActError("У позиции не указано название.")
        if "|" in name:
            raise ActError("Название позиции не должно содержать «|».")
        if len(name) > MAX_ITEM_NAME_LEN:
            raise ActError(f"Название позиции длиннее {MAX_ITEM_NAME_LEN} символов.")
        try:
            qty = int(raw.get("qty", 1))
            price_kop = int(raw.get("price_kop", -1))
        except (TypeError, ValueError):
            raise ActError("Некорректное количество или цена.")
        if not 1 <= qty <= MAX_QTY:
            raise ActError(f"Количество должно быть от 1 до {MAX_QTY}.")
        if not 0 <= price_kop <= MAX_PRICE_KOP:
            raise ActError("Некорректная цена.")
        items.append(ActItem(name=name, qty=qty, price_kop=price_kop))

    date = str(data.get("date", "")).strip()
    if not _DATE_RE.match(date):
        date = datetime.now().strftime("%d.%m.%Y %H:%M")

    return Act(date=date, items=tuple(items))


def act_to_json_bytes(act: Act) -> bytes:
    """JSON-документ акта для прикрепления к сообщению Telegram."""
    payload = {
        "app_origin": "act",
        "date": act.date,
        "items": [
            {"name": item.name, "qty": item.qty, "price_kop": item.price_kop}
            for item in act.items
        ],
    }
    return json.dumps(payload, ensure_ascii=False, indent=2).encode("utf-8")


def parse_act_json_bytes(data: bytes) -> Act:
    try:
        raw = json.loads(data.decode("utf-8-sig"))
    except Exception:
        raise ActError("Не удалось прочитать JSON акта.")
    return parse_act_payload(raw)


SAVE_ACT_TIMEOUT = 10.0


async def save_act_to_db(
    acts_url: str,
    act: Act,
    operator_id: int,
    operator_name: str,
) -> bool:
    """Сохранить акт в базу D1 через воркер. Ошибки не критичны для отправки."""
    if not acts_url:
        logger.warning("Сохранение акта в базу не настроено (VTIHUB_ACTS_URL).")
        return False

    endpoint = acts_url.rstrip("/") + "/acts"
    payload = {
        "date": act.date,
        "operator": operator_name,
        "items": [
            {"name": item.name, "qty": item.qty, "price_kop": item.price_kop}
            for item in act.items
        ],
    }
    timeout = aiohttp.ClientTimeout(total=SAVE_ACT_TIMEOUT)
    try:
        async with aiohttp.ClientSession(timeout=timeout) as session:
            async with session.post(endpoint, json=payload) as response:
                if response.status != 200:
                    details = (await response.text())[:200]
                    logger.warning(
                        "Воркер не сохранил акт (HTTP %s): %s",
                        response.status,
                        details,
                    )
                    return False
        return True
    except Exception as e:
        logger.warning("Не удалось сохранить акт в базу: %s", e)
        return False


def build_act_caption(act: Act, operator_name: str) -> str:
    lines = [
        "🧾 <b>Акт выполненных работ</b>",
        "",
        f"👤 Отправил(а): {escape_html(operator_name)}",
        f"🕒 Дата: {escape_html(act.date)}",
        "--- Позиции ---",
    ]
    for item in act.items:
        lines.append(
            f"• {escape_html(item.name)} — {item.qty} × {format_money(item.price_kop)}"
            f" = {format_money(item.qty * item.price_kop)} руб."
        )
    lines.append("")
    lines.append(f"<b>ИТОГО: {format_money(act.total_kop)} руб.</b>")
    return "\n".join(lines)


def build_act_keyboard() -> InlineKeyboardMarkup:
    buttons = [InlineKeyboardButton(text="🖨️ Печать", callback_data="print_act")]
    return InlineKeyboardMarkup(inline_keyboard=[buttons])


async def print_act(acter_path: str, act: Act) -> None:
    """Напечатать акт на чековом принтере через acter.exe --print."""
    if not acter_path or not os.path.isfile(acter_path):
        raise ActPrintError(f"не найден acter.exe: {acter_path or '(путь не задан)'}")

    command = [acter_path, "--print", "--date", act.date]
    for item in act.items:
        command += ["--item", f"{item.name} | {item.qty} | {_price_arg(item.price_kop)}"]

    try:
        process = await asyncio.create_subprocess_exec(
            *command,
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
        )
    except OSError as e:
        raise ActPrintError(f"не удалось запустить acter.exe: {e}")

    try:
        stdout, stderr = await asyncio.wait_for(
            process.communicate(), timeout=ACT_PRINT_TIMEOUT
        )
    except asyncio.TimeoutError:
        try:
            process.kill()
        except Exception:
            pass
        raise ActPrintError(f"таймаут печати ({ACT_PRINT_TIMEOUT:.0f} с)")

    if process.returncode != 0:
        details = (stderr or stdout or b"").decode(errors="replace").strip()
        raise ActPrintError(f"acter вернул код {process.returncode}: {details[:300]}")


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


def register_act_print_handler(dp, acter_path: str) -> None:
    @dp.callback_query(F.data == "print_act")
    async def print_act_handler(callback: CallbackQuery, bot: Bot):
        user_id = callback.from_user.id

        try:
            await callback.answer("Печать акта 🖨️")
        except TelegramBadRequest:
            logger.warning("Клик от %s устарел.", user_id)
        except Exception as e:
            logger.error("Не удалось ответить на callback: %s", e)

        if not callback.message or not isinstance(callback.message, Message):
            return

        document = callback.message.document
        if not document:
            await bot.send_message(user_id, "❌ JSON-файл акта не найден в сообщении.")
            return

        temp_msg: Message | None = None
        try:
            temp_msg = await bot.send_message(user_id, "⌛ Печать...")
        except Exception as e:
            logger.warning("Не удалось отправить статусное сообщение пользователю %s: %s", user_id, e)

        success = False
        try:
            downloaded = await bot.download(document)
            if downloaded is None:
                raise ActError("не удалось скачать JSON акта из Telegram")
            act = parse_act_json_bytes(downloaded.read())
            async with PRINT_LOCK:
                logger.info(
                    "Печать акта: %s, позиций: %s, итого: %s руб.",
                    act.date,
                    len(act.items),
                    format_money(act.total_kop),
                )
                await print_act(acter_path, act)
            success = True
        except ActError as e:
            logger.error("Некорректный JSON акта: %s", e)
            await bot.send_message(user_id, f"❌ Некорректный файл акта: {escape_html(str(e))}")
        except ActPrintError as e:
            logger.error("Ошибка печати акта: %s", e)
            await bot.send_message(user_id, "❌ Не удалось напечатать. Проверьте принтер.")
        except Exception as e:
            logger.error("Ошибка печати акта: %s", e, exc_info=True)
            await bot.send_message(user_id, "❌ Ошибка при отправке на принтер.")
        finally:
            await _finish_status(temp_msg, success)
