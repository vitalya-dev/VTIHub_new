"""Read-only access to the external SQLite case database."""

from __future__ import annotations

import logging
import sqlite3
from typing import Optional

logger = logging.getLogger(__name__)

NEW_CASES_QUERY = """
    SELECT
        c.primkey_case, c.case_number, c.department, c.type, c.manufacturer,
        c.model, c.serial, c.reason, c.equipment, c.defects, c.condition,
        c.fellow, c.client, c.phone, c.dp_phone, c.date_input,
        c.note_output, c.client_text,
        f.fellow_nickname, f.fellow_name
    FROM cases c
    LEFT JOIN fellows f ON c.fellow = f.primkey_fellow
    WHERE c.primkey_case > ?
    ORDER BY c.primkey_case ASC
"""


def connect_db(db_path: str) -> Optional[sqlite3.Connection]:
    """Open a read-only SQLite connection (we must never write to the source DB)."""
    try:
        conn = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
        conn.row_factory = sqlite3.Row
        return conn
    except sqlite3.Error as e:
        logger.error("Ошибка подключения к БД %s: %s", db_path, e)
        return None


def get_initial_max_case_id(db_path: str) -> int:
    """Return the current maximum case id so old cases are not replayed on first run."""
    conn = connect_db(db_path)
    max_id = 0
    if conn:
        try:
            cursor = conn.cursor()
            cursor.execute("SELECT MAX(primkey_case) FROM cases")
            result = cursor.fetchone()
            if result and result[0] is not None:
                max_id = int(result[0])
                logger.info("Начальный максимальный ID в БД: %s", max_id)
            else:
                logger.info("БД пуста или заявок нет, начинаем с ID 0.")
        except sqlite3.Error as e:
            logger.error("Ошибка при получении максимального ID: %s", e)
        finally:
            conn.close()
    return max_id


def get_new_cases_from_db(db_path: str, last_id: int) -> list[sqlite3.Row]:
    """Return all cases with primkey_case strictly greater than last_id."""
    conn = connect_db(db_path)
    new_cases: list[sqlite3.Row] = []
    if conn:
        try:
            cursor = conn.cursor()
            cursor.execute(NEW_CASES_QUERY, (last_id,))
            new_cases = cursor.fetchall()
            if new_cases:
                logger.info("Найдено %s новых заявок в БД (после ID %s).", len(new_cases), last_id)
        except sqlite3.Error as e:
            logger.error("Ошибка при получении новых заявок: %s", e)
        finally:
            conn.close()
    return new_cases
