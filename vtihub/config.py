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
DEFAULT_HEARTBEAT_URL = "https://vtihub.vitalya-dev.workers.dev/heartbeat"
DEFAULT_STATE_SECRET = "your_very_secret_and_unique_key_here"


@dataclass(frozen=True)
class Settings:
    """All runtime settings in one place."""

    token: str
    printer_name: str = ""
    sumatra_path: str = ""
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
    parser.add_argument("--channel", dest="channel_id", default=None, help="Target Channel ID (e.g. -1001234567890)")
    parser.add_argument("--db", dest="db_path", default=None, help="Path to the SQLite database on Samba share")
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
        channel_id=pick(args.channel_id, "VTIHUB_CHANNEL"),
        db_path=pick(args.db_path, "VTIHUB_DB"),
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
