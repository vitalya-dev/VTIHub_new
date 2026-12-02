"""Application configuration: CLI arguments + environment variables."""

from __future__ import annotations

import argparse
import os
from dataclasses import dataclass
from pathlib import Path

# Корень проекта: .../VTIHub_new
BASE_DIR = Path(__file__).resolve().parent.parent

DEFAULT_WEB_APP_URL = "https://vitalya-dev.github.io/VTIHub_new/ticket_app.html"
DEFAULT_HEARTBEAT_URL = "https://vtihub.vitalya-dev.workers.dev/heartbeat"
DEFAULT_STATE_SECRET = "your_very_secret_and_unique_key_here"


@dataclass(frozen=True)
class Settings:
    """All runtime settings in one place."""

    token: str
    printer_name: str = ""
    channel_id: str = ""
    db_path: str = ""
    web_app_url: str = DEFAULT_WEB_APP_URL
    heartbeat_url: str = DEFAULT_HEARTBEAT_URL
    cache_dir: Path = BASE_DIR / "pdf_cache"
    state_dir: Path = BASE_DIR / "bot_data"
    state_secret: str = DEFAULT_STATE_SECRET

    def ensure_dirs(self) -> None:
        """Create runtime directories if they do not exist yet."""
        self.cache_dir.mkdir(parents=True, exist_ok=True)
        self.state_dir.mkdir(parents=True, exist_ok=True)


def _env(name: str, default: str = "") -> str:
    value = os.environ.get(name)
    return value if value else default


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="VTI Hub Ticket Bot on Aiogram 3")
    parser.add_argument("--token", default="", help="Telegram Bot Token (or VTIHUB_TOKEN)")
    parser.add_argument("--print", dest="printer_name", default="", help="Printer name for PDFXCview")
    parser.add_argument("--channel", dest="channel_id", default="", help="Target Channel ID (e.g. -1001234567890)")
    parser.add_argument("--db", dest="db_path", default="", help="Path to the SQLite database on Samba share")
    return parser.parse_args(argv)


def load_settings(argv: list[str] | None = None) -> Settings:
    """Build settings with precedence: CLI > environment > defaults."""
    args = parse_args(argv)

    settings = Settings(
        token=args.token or _env("VTIHUB_TOKEN"),
        printer_name=args.printer_name or _env("VTIHUB_PRINTER"),
        channel_id=args.channel_id or _env("VTIHUB_CHANNEL"),
        db_path=args.db_path or _env("VTIHUB_DB"),
        web_app_url=_env("VTIHUB_WEB_APP_URL", DEFAULT_WEB_APP_URL),
        heartbeat_url=_env("VTIHUB_HEARTBEAT_URL", DEFAULT_HEARTBEAT_URL),
        cache_dir=Path(_env("VTIHUB_CACHE_DIR", str(BASE_DIR / "pdf_cache"))),
        state_dir=Path(_env("VTIHUB_STATE_DIR", str(BASE_DIR / "bot_data"))),
        state_secret=_env("VTIHUB_STATE_SECRET", DEFAULT_STATE_SECRET),
    )

    if not settings.token:
        raise SystemExit(
            "Не задан токен бота. Передайте --token или переменную окружения VTIHUB_TOKEN."
        )

    return settings
