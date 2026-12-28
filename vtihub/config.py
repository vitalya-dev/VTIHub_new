"""Application configuration: CLI arguments + environment variables."""

from __future__ import annotations

import argparse
import logging
import os
from dataclasses import dataclass
from pathlib import Path

# Корень проекта: .../VTIHub_new
BASE_DIR = Path(__file__).resolve().parent.parent

DEFAULT_WEB_APP_URL = "https://vitalya-dev.github.io/VTIHub_new/web/ticket_app.html"
DEFAULT_ACT_APP_URL = "https://vitalya-dev.github.io/VTIHub_new/web/act_app.html?v=6"
DEFAULT_HEARTBEAT_URL = "https://vtihub.vitalya-dev.workers.dev/heartbeat"
DEFAULT_ACTS_URL = "https://vtihub.vitalya-dev.workers.dev"
DEFAULT_STATE_SECRET = "your_very_secret_and_unique_key_here"
DEFAULT_OFFLINE_HOST = "127.0.0.1"
DEFAULT_OFFLINE_PORT = 8765
DEFAULT_LABELER_PATH = str(BASE_DIR / "labeler" / "labeler.exe")
DEFAULT_ACTER_PATH = str(BASE_DIR / "acter" / "acter.exe")


@dataclass(frozen=True)
class Settings:
    """All runtime settings in one place."""

    token: str
    printer_name: str = ""
    sumatra_path: str = ""
    labeler_path: str = DEFAULT_LABELER_PATH
    acter_path: str = DEFAULT_ACTER_PATH
    channel_id: str = ""
    db_path: str = ""
    web_app_url: str = DEFAULT_WEB_APP_URL
    act_app_url: str = DEFAULT_ACT_APP_URL
    heartbeat_url: str = DEFAULT_HEARTBEAT_URL
    acts_url: str = DEFAULT_ACTS_URL
    cache_dir: Path = BASE_DIR / "pdf_cache"
    state_dir: Path = BASE_DIR / "bot_data"
    state_secret: str = DEFAULT_STATE_SECRET
    offline: bool = False
    offline_host: str = DEFAULT_OFFLINE_HOST
    offline_port: int = DEFAULT_OFFLINE_PORT

    def ensure_dirs(self) -> None:
        """Create runtime directories if they do not exist yet."""
        self.cache_dir.mkdir(parents=True, exist_ok=True)
        self.state_dir.mkdir(parents=True, exist_ok=True)


def _env(name: str, default: str = "") -> str:
    value = os.environ.get(name)
    return value if value else default


def _env_bool(name: str) -> bool:
    return _env(name).strip().lower() in {"1", "true", "yes", "on"}


def _env_int(name: str, default: int) -> int:
    raw = _env(name)
    if not raw:
        return default
    try:
        return int(raw)
    except ValueError:
        logging.getLogger(__name__).warning(
            "Некорректное значение %s=%r, использую %s", name, raw, default
        )
        return default


def _load_dotenv(path: Path = BASE_DIR / ".env") -> None:
    """Load KEY=VALUE pairs from .env without overriding real environment variables."""
    if not path.exists():
        return
    try:
        for raw_line in path.read_text(encoding="utf-8").splitlines():
            line = raw_line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, value = line.split("=", 1)
            key = key.strip()
            value = value.strip().strip('"').strip("'")
            if key:
                os.environ.setdefault(key, value)
    except Exception as e:
        logging.getLogger(__name__).warning("Не удалось прочитать %s: %s", path, e)


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="VTI Hub Ticket Bot on Aiogram 3")
    parser.add_argument("--token", default=None, help="Telegram Bot Token (or VTIHUB_TOKEN)")
    parser.add_argument("--print", dest="printer_name", default=None, help="Printer name for PDFXCview")
    parser.add_argument(
        "--labeler",
        dest="labeler_path",
        default=None,
        help="Path to labeler.exe for direct TSPL printing (or VTIHUB_LABELER)",
    )
    parser.add_argument(
        "--acter",
        dest="acter_path",
        default=None,
        help="Path to acter.exe for act printing (or VTIHUB_ACTER)",
    )
    parser.add_argument("--channel", dest="channel_id", default=None, help="Target Channel ID (e.g. -1001234567890)")
    parser.add_argument("--db", dest="db_path", default=None, help="Path to the SQLite database on Samba share")
    parser.add_argument(
        "--offline",
        action="store_true",
        help="Запустить локальный веб-сервер печати (работает без Telegram и интернета)",
    )
    parser.add_argument(
        "--offline-host",
        dest="offline_host",
        default=None,
        help="Адрес локального сервера печати (or VTIHUB_OFFLINE_HOST, по умолчанию 127.0.0.1)",
    )
    parser.add_argument(
        "--offline-port",
        dest="offline_port",
        default=None,
        type=int,
        help="Порт локального сервера печати (or VTIHUB_OFFLINE_PORT, по умолчанию 8765)",
    )
    return parser.parse_args(argv)


def load_settings(argv: list[str] | None = None) -> Settings:
    """Build settings with precedence: CLI > environment > .env > defaults."""
    _load_dotenv()
    args = parse_args(argv)

    def pick(cli_value: str | None, env_name: str) -> str:
        # Явно переданный пустой аргумент (--db "") отключает значение из env.
        return cli_value if cli_value is not None else _env(env_name)

    settings = Settings(
        token=pick(args.token, "VTIHUB_TOKEN"),
        printer_name=pick(args.printer_name, "VTIHUB_PRINTER"),
        sumatra_path=pick(None, "VTIHUB_SUMATRA_PATH"),
        labeler_path=pick(args.labeler_path, "VTIHUB_LABELER") or DEFAULT_LABELER_PATH,
        acter_path=pick(args.acter_path, "VTIHUB_ACTER") or DEFAULT_ACTER_PATH,
        channel_id=pick(args.channel_id, "VTIHUB_CHANNEL"),
        db_path=pick(args.db_path, "VTIHUB_DB"),
        web_app_url=_env("VTIHUB_WEB_APP_URL", DEFAULT_WEB_APP_URL),
        act_app_url=_env("VTIHUB_ACT_APP_URL", DEFAULT_ACT_APP_URL),
        heartbeat_url=_env("VTIHUB_HEARTBEAT_URL", DEFAULT_HEARTBEAT_URL),
        acts_url=_env("VTIHUB_ACTS_URL", DEFAULT_ACTS_URL),
        cache_dir=Path(_env("VTIHUB_CACHE_DIR", str(BASE_DIR / "pdf_cache"))),
        state_dir=Path(_env("VTIHUB_STATE_DIR", str(BASE_DIR / "bot_data"))),
        state_secret=_env("VTIHUB_STATE_SECRET", DEFAULT_STATE_SECRET),
        offline=args.offline or _env_bool("VTIHUB_OFFLINE"),
        offline_host=pick(args.offline_host, "VTIHUB_OFFLINE_HOST") or DEFAULT_OFFLINE_HOST,
        offline_port=args.offline_port
        if args.offline_port is not None
        else _env_int("VTIHUB_OFFLINE_PORT", DEFAULT_OFFLINE_PORT),
    )

    # В оффлайн-режиме токен и Telegram не нужны: печатаем локально.
    if not settings.token and not settings.offline:
        raise SystemExit(
            "Не задан токен бота. Передайте --token или переменную окружения VTIHUB_TOKEN."
        )

    return settings
