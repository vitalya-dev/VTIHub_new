"""Entry point for the VTIHub ticket bot.

Usage is unchanged:

    python VTIHubBot.py --token ... --db ... --channel ... --print ...
"""

import asyncio
import logging

from vtihub.app import main

logger = logging.getLogger(__name__)


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        logger.info("Бот остановлен пользователем (KeyboardInterrupt).")
    except Exception as e:
        logger.critical("Бот завершил работу из-за ошибки: %s", e, exc_info=True)
        print("\n" + "!" * 50)
        print("КРИТИЧЕСКАЯ ОШИБКА: Бот упал.")
        print("Текст ошибки приведен выше. Проверьте подключение к сети и базе данных.")
        print("!" * 50)
        input("\nНажмите [ENTER], чтобы закрыть это окно...")
