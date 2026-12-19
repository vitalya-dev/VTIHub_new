r"""Local web server that prints labels without Telegram or the internet.

Запуск: ``python VTIHubBot.py --offline`` (или ``--offline --print "\\server\printer"``).
Страница отдаётся из ``web/offline.html``; форма шлёт ``POST /api/print`` с JSON
``{"phone": ..., "description": ..., "copies": 1|2|3}``.
"""

from __future__ import annotations

import asyncio
import logging
import os
from datetime import datetime
from pathlib import Path

from aiohttp import web

from . import label
from .config import BASE_DIR, Settings
from .formatting import format_phone_number
from .printing import (
    PRINT_LOCK,
    LabelPayload,
    PrintError,
    has_labeler,
    print_ticket,
)

logger = logging.getLogger(__name__)

WEB_DIR = BASE_DIR / "web"
OFFLINE_OPERATOR_NAME = "WEB"
MAX_OFFLINE_COPIES = 3

_cache_headers = {"Cache-Control": "no-store"}


async def _handle_index(request: web.Request) -> web.StreamResponse:
    return web.FileResponse(WEB_DIR / "offline.html", headers=_cache_headers)


async def _handle_css(request: web.Request) -> web.StreamResponse:
    return web.FileResponse(WEB_DIR / "offline.css", headers=_cache_headers)


async def _handle_js(request: web.Request) -> web.StreamResponse:
    return web.FileResponse(WEB_DIR / "offline.js", headers=_cache_headers)


async def _handle_health(request: web.Request) -> web.StreamResponse:
    return web.json_response({"ok": True})


def _error(message: str, status: int = 400) -> web.Response:
    return web.json_response({"ok": False, "error": message}, status=status)


def _parse_copies(raw: object) -> int:
    try:
        copies = int(raw)  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return 1
    return min(MAX_OFFLINE_COPIES, max(1, copies))


async def _handle_print(request: web.Request) -> web.StreamResponse:
    try:
        payload = await request.json()
    except Exception:
        return _error("Некорректный запрос.")

    if not isinstance(payload, dict):
        return _error("Некорректный запрос.")

    raw_phone = str(payload.get("phone", "")).strip()
    description = str(payload.get("description", "")).strip()
    copies = _parse_copies(payload.get("copies", 1))

    if sum(ch.isdigit() for ch in raw_phone) < 10:
        return _error("Введите номер телефона (10–11 цифр).")

    settings: Settings = request.app["settings"]
    if not settings.printer_name:
        return _error("Принтер не настроен.", status=503)

    formatted_phone = format_phone_number(raw_phone)
    current_time = datetime.now().strftime("%Y-%m-%d %H:%M")
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S_%f")
    pdf_path = settings.cache_dir / f"offline_{timestamp}.pdf"
    payload = LabelPayload(
        phone=formatted_phone,
        operator_name=OFFLINE_OPERATOR_NAME,
        time_str=current_time,
        description=description,
    )

    try:
        settings.cache_dir.mkdir(parents=True, exist_ok=True)
        if not has_labeler(settings.labeler_path):
            # Без labeler.exe — прежний путь через PDF (SumatraPDF/PDFXCview).
            result = await asyncio.to_thread(
                label.create_label,
                filename=str(pdf_path),
                operator_name=OFFLINE_OPERATOR_NAME,
                phone=formatted_phone,
                time_str=current_time,
                description=description,
            )
            if not result or not os.path.exists(result):
                logger.error("Оффлайн-печать: PDF не создан (%s).", pdf_path)
                return _error("Не удалось создать PDF этикетки.", status=500)

        logger.info("Оффлайн-печать этикетки: %s x%s", formatted_phone, copies)
        async with PRINT_LOCK:
            await print_ticket(
                str(pdf_path),
                copies,
                settings.printer_name,
                sumatra_path=settings.sumatra_path,
                labeler_path=settings.labeler_path,
                payload=payload,
            )

        return web.json_response({"ok": True, "copies": copies})
    except PrintError as e:
        logger.error("Оффлайн-печать: ошибка принтера: %s", e)
        return _error("Не удалось напечатать. Проверьте принтер.", status=502)
    except Exception as e:
        logger.error("Оффлайн-печать: ошибка: %s", e, exc_info=True)
        return _error("Ошибка при печати.", status=500)
    finally:
        try:
            if pdf_path.exists():
                pdf_path.unlink()
        except OSError as e:
            logger.warning("Не удалось удалить временный PDF %s: %s", pdf_path, e)


def build_app(settings: Settings) -> web.Application:
    app = web.Application()
    app["settings"] = settings
    app.router.add_get("/", _handle_index)
    app.router.add_get("/offline.css", _handle_css)
    app.router.add_get("/offline.js", _handle_js)
    app.router.add_get("/api/health", _handle_health)
    app.router.add_post("/api/print", _handle_print)
    return app


async def serve(settings: Settings) -> None:
    """Start the offline printing server and run until cancelled."""
    if not settings.printer_name:
        logger.warning(
            "Принтер не настроен (VTIHUB_PRINTER/--print). Печать будет отвечать ошибкой."
        )

    app = build_app(settings)
    runner = web.AppRunner(app)
    await runner.setup()
    site = web.TCPSite(runner, settings.offline_host, settings.offline_port)
    await site.start()

    url = f"http://{settings.offline_host}:{settings.offline_port}"
    logger.info("🖨️ Оффлайн-печать запущена: %s", url)
    logger.info("Откройте страницу в браузере и печатайте без интернета.")

    try:
        await asyncio.Event().wait()
    finally:
        await runner.cleanup()
        logger.info("Оффлайн-печать остановлена.")
