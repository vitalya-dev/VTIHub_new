"""Background heartbeat task pinging the Cloudflare worker."""

from __future__ import annotations

import asyncio
import logging

import aiohttp

logger = logging.getLogger(__name__)


async def heartbeat_loop(url: str, interval: int = 60) -> None:
    """POST to the worker every ``interval`` seconds to signal the bot is alive."""
    logger.info("Запуск фоновой задачи heartbeat (каждые %s секунд)...", interval)
    timeout = aiohttp.ClientTimeout(total=10)

    async with aiohttp.ClientSession(timeout=timeout) as session:
        while True:
            try:
                async with session.post(url) as response:
                    if response.status == 200:
                        logger.info("Heartbeat успешно отправлен на воркер.")
                    else:
                        logger.warning("Heartbeat отправлен, но воркер вернул статус: %s", response.status)
            except asyncio.CancelledError:
                raise
            except Exception as e:
                logger.error("Ошибка при отправке heartbeat: %s", e)

            await asyncio.sleep(interval)
