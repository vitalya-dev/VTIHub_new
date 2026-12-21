"""Application wiring: dispatcher, background tasks and the polling runner."""

from __future__ import annotations

import asyncio
import logging
import os
import time
from pathlib import Path

from aiogram import Bot, Dispatcher
from aiogram.client.default import DefaultBotProperties
from aiogram.enums import ParseMode

from . import offline_server
from .acts import register_act_print_handler
from .config import Settings, load_settings
from .handlers import register_handlers
from .heartbeat import heartbeat_loop
from .printing import register_print_handler
from .watcher import monitor_database

logger = logging.getLogger(__name__)

CACHE_MAX_AGE_HOURS = 24


def configure_logging() -> None:
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s - %(levelname)s - %(name)s - %(message)s",
    )


def cleanup_cache(cache_dir: Path, max_age_hours: int = CACHE_MAX_AGE_HOURS) -> int:
    """Remove generated PDFs older than ``max_age_hours``. Returns removed count."""
    if not cache_dir.exists():
        return 0

    cutoff = time.time() - max_age_hours * 3600
    removed = 0
    for entry in cache_dir.iterdir():
        try:
            if entry.is_file() and entry.stat().st_mtime < cutoff:
                entry.unlink()
                removed += 1
        except OSError as e:
            logger.warning("Не удалось удалить старый файл кэша %s: %s", entry, e)
    if removed:
        logger.info("Кэш PDF очищен: удалено %s файл(ов) старше %s ч.", removed, max_age_hours)
    return removed


def build_dispatcher(settings: Settings) -> Dispatcher:
    dp = Dispatcher()
    register_handlers(dp, settings)
    register_print_handler(
        dp,
        settings.printer_name,
        settings.cache_dir,
        settings.sumatra_path,
        settings.labeler_path,
    )
    register_act_print_handler(dp, settings.acter_path, settings.cache_dir)

    background_tasks: list[asyncio.Task] = []

    @dp.startup()
    async def on_startup(bot: Bot):
        logger.info("Запускаем heartbeat задачу...")
        background_tasks.append(asyncio.create_task(heartbeat_loop(settings.heartbeat_url)))

        if settings.db_path:
            logger.info("Запускаем фоновые задачи БД...")
            background_tasks.append(
                asyncio.create_task(
                    monitor_database(
                        settings.db_path,
                        bot,
                        settings.cache_dir,
                        settings.state_dir,
                        settings.state_secret,
                        settings.channel_id,
                        settings.labeler_path,
                    )
                )
            )
        else:
            logger.info("Путь к БД не указан (--db). Мониторинг отключен.")

    @dp.shutdown()
    async def on_shutdown():
        for task in background_tasks:
            task.cancel()
        if background_tasks:
            await asyncio.gather(*background_tasks, return_exceptions=True)
        background_tasks.clear()

    return dp


async def _poll_with_retries(bot: Bot, dp: Dispatcher, settings: Settings) -> None:
    max_retries = 100
    base_delay = 5

    for attempt in range(1, max_retries + 1):
        try:
            logger.info("Попытка инициализации ресурсов #%s...", attempt)

            if settings.db_path and not os.path.exists(settings.db_path):
                raise FileNotFoundError(f"База данных не найдена по пути: {settings.db_path}")

            me = await bot.get_me()
            logger.info("✅ Соединение установлено! Бот @%s готов.", me.username)

            await bot.delete_webhook(drop_pending_updates=True)
            await dp.start_polling(bot)
            return

        except Exception as e:
            if attempt == max_retries:
                logger.critical("❌ Все попытки инициализации исчерпаны.")
                raise

            current_delay = min(base_delay * (2 ** (attempt - 1)), 160)
            logger.warning("⚠️ Ресурс не готов (попытка %s): %s", attempt, e)
            logger.info("Следующая попытка через %s сек...", current_delay)
            await asyncio.sleep(current_delay)


async def main(argv: list[str] | None = None) -> None:
    configure_logging()

    settings = load_settings(argv)
    settings.ensure_dirs()
    await asyncio.to_thread(cleanup_cache, settings.cache_dir)

    if settings.offline:
        logger.info("--- ЗАПУСК ОФФЛАЙН-ПЕЧАТИ ---")
        await offline_server.serve(settings)
        return

    logger.info("--- ЗАПУСК СИСТЕМЫ ---")
    logger.info("Ожидание 5 секунд для первичной инициализации...")
    await asyncio.sleep(5)

    bot = Bot(token=settings.token, default=DefaultBotProperties(parse_mode=ParseMode.HTML))
    dp = build_dispatcher(settings)

    try:
        await _poll_with_retries(bot, dp, settings)
    finally:
        await bot.session.close()
        logger.info("📡 Сессия закрыта.")
