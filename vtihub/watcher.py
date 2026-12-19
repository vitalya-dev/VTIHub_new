"""Background database watcher that publishes newly arrived cases."""

from __future__ import annotations

import asyncio
import logging
import os
from pathlib import Path

from aiogram import Bot

from . import db
from . import state
from .tickets import process_and_send_db_case

logger = logging.getLogger(__name__)


async def _process_batch(
    cases: list,
    last_known_id: int,
    bot: Bot,
    cache_dir: Path,
    channel_id: str,
    labeler_path: str = "",
) -> int:
    """Process a batch and return the highest successfully handled case id."""
    max_id = last_known_id
    for case_row in cases:
        await process_and_send_db_case(
            case_row, bot, cache_dir, channel_id, labeler_path=labeler_path
        )
        if case_row["primkey_case"] > max_id:
            max_id = case_row["primkey_case"]
    return max_id


async def monitor_database(
    db_path: str,
    bot: Bot,
    cache_dir: Path,
    state_dir: Path,
    secret: str,
    channel_id: str = "",
    labeler_path: str = "",
) -> None:
    """Poll the SQLite file and publish every new case."""
    if not os.path.exists(db_path):
        logger.error("Файл БД не найден по пути: %s. Мониторинг остановлен.", db_path)
        return

    logger.info("Начинаем мониторинг базы данных: %s", db_path)

    db_name = os.path.splitext(os.path.basename(db_path))[0]
    id_storage_file_path = state_dir / f"last_processed_id_{db_name}.json"

    last_known_id = state.load_last_known_id(id_storage_file_path, secret)
    if last_known_id is None:
        logger.info("Файл памяти не найден или пуст. Ищем максимальный ID в базе...")
        last_known_id = await asyncio.to_thread(db.get_initial_max_case_id, db_path)
        state.save_last_known_id(id_storage_file_path, last_known_id, secret)
        logger.info("Начинаем работу с ID: %s", last_known_id)
    else:
        logger.info("Загружен последний обработанный ID из памяти: %s", last_known_id)

    logger.info("Проверяем, не накопились ли новые заявки пока бот спал...")
    initial_cases = await asyncio.to_thread(db.get_new_cases_from_db, db_path, last_known_id)
    if initial_cases:
        logger.info("Найдено %s пропущенных заявок! Начинаем обработку.", len(initial_cases))
        new_last_id = await _process_batch(
            initial_cases, last_known_id, bot, cache_dir, channel_id, labeler_path
        )
        if new_last_id > last_known_id:
            last_known_id = new_last_id
            state.save_last_known_id(id_storage_file_path, last_known_id, secret)
            logger.info("Пропущенные заявки обработаны. Новый последний ID: %s", last_known_id)
    else:
        logger.info("Пропущенных заявок нет. База актуальна.")

    last_mtime = os.path.getmtime(db_path)

    while True:
        try:
            await asyncio.sleep(3)

            current_mtime = os.path.getmtime(db_path)
            if current_mtime == last_mtime:
                continue

            logger.info("🚨 Обнаружено изменение файла БД! Ждем завершения записи...")
            last_mtime = current_mtime

            # Даём внешней программе время полностью дописать файл.
            await asyncio.sleep(2)
            new_cases = await asyncio.to_thread(db.get_new_cases_from_db, db_path, last_known_id)

            if not new_cases:
                logger.info("Изменения в БД есть, но новых заявок (с бóльшим ID) не найдено.")
                continue

            new_last_id = await _process_batch(
                new_cases, last_known_id, bot, cache_dir, channel_id, labeler_path
            )
            if new_last_id > last_known_id:
                last_known_id = new_last_id
                state.save_last_known_id(id_storage_file_path, last_known_id, secret)
                logger.info("Память обновлена. Новый последний ID: %s", last_known_id)

        except FileNotFoundError:
            logger.warning("Потерян доступ к файлу БД (%s). Проверяю снова через 5 секунд...", db_path)
            await asyncio.sleep(5)
        except Exception as e:
            logger.error("Непредвиденная ошибка при мониторинге БД: %s", e, exc_info=True)
            await asyncio.sleep(5)
