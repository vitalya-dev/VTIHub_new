"""Persistent last-processed-case-id storage protected by a hash."""

from __future__ import annotations

import hashlib
import json
import logging
import os
from pathlib import Path
from typing import Optional

logger = logging.getLogger(__name__)


def _make_hash(last_id: int, secret: str) -> str:
    return hashlib.sha256(f"{last_id}{secret}".encode("utf-8")).hexdigest()


def load_last_known_id(file_path: Path, secret: str) -> Optional[int]:
    """Load the last processed id and verify it was not edited by hand."""
    try:
        if not file_path.exists():
            return None

        with file_path.open("r", encoding="utf-8") as f:
            data = json.load(f)

        stored_id = data.get("last_id")
        stored_hash = data.get("hash")

        if stored_id is None or stored_hash is None or not isinstance(stored_id, int):
            logger.warning("Неверный формат данных в файле памяти: %s", file_path)
            return None

        if _make_hash(stored_id, secret) == stored_hash:
            return stored_id

        logger.critical("ВНИМАНИЕ: Файл памяти %s поврежден! Хеши не совпадают.", file_path)
        return None
    except Exception as e:
        logger.error("Ошибка чтения ID из файла %s: %s", file_path, e)
        return None


def save_last_known_id(file_path: Path, last_id: int, secret: str) -> None:
    """Store the last processed id together with its verification hash."""
    try:
        os.makedirs(file_path.parent, exist_ok=True)
        data_to_store = {"last_id": last_id, "hash": _make_hash(last_id, secret)}
        with file_path.open("w", encoding="utf-8") as f:
            json.dump(data_to_store, f)
    except Exception as e:
        logger.error("Ошибка сохранения ID %s в файл %s: %s", last_id, file_path, e)
