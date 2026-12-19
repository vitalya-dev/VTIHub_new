"""Print handler: sends a label to a Windows printer.

Основной путь — TSPL/TSPL2 raw: ``labeler.exe --tspl`` рисует этикетку в
1-битную картинку и отдаёт готовое задание, бот пишет байты в очередь
принтера (datatype RAW) без драйвера, SumatraPDF и PDF. Для старых заявок
без сохранённых полей этикетки — прежний путь через PDF + SumatraPDF.
"""

from __future__ import annotations

import asyncio
import ctypes
import json
import logging
import os
import shutil
import tempfile
from ctypes import wintypes
from dataclasses import asdict, dataclass
from pathlib import Path

from aiogram import Bot, F
from aiogram.exceptions import TelegramBadRequest
from aiogram.types import CallbackQuery, Message

logger = logging.getLogger(__name__)

PRINT_TIMEOUT = 30.0
MAX_COPIES = 10
# Общий лок на все отправки: бот и оффлайн-сервер не должны печатать одновременно.
PRINT_LOCK = asyncio.Lock()

SUMATRA_CANDIDATES = (
    r"C:\Program Files\SumatraPDF\SumatraPDF.exe",
    r"C:\Program Files (x86)\SumatraPDF\SumatraPDF.exe",
    os.path.expandvars(r"%LOCALAPPDATA%\SumatraPDF\SumatraPDF.exe"),
)


class PrintError(RuntimeError):
    """Raised when the PDF could not be sent to the printer."""


@dataclass(frozen=True)
class LabelPayload:
    """Поля этикетки для прямой TSPL-печати и для PDF-превью."""

    phone: str
    operator_name: str
    time_str: str
    description: str


def _copies_from_callback(data: str) -> int:
    if ":" not in data:
        return 1
    try:
        return min(MAX_COPIES, max(1, int(data.split(":", 1)[1])))
    except (IndexError, ValueError):
        return 1


# ---------- sidecar с полями этикетки рядом с PDF ----------


def label_payload_path(pdf_path: str | Path) -> Path:
    return Path(pdf_path).with_suffix(".json")


def save_label_payload(pdf_path: str | Path, payload: LabelPayload) -> None:
    """Сохранить поля этикетки рядом с PDF, чтобы печать не зависела от PDF."""
    try:
        label_payload_path(pdf_path).write_text(
            json.dumps(asdict(payload), ensure_ascii=False),
            encoding="utf-8",
        )
    except OSError as e:
        logger.warning("Не удалось сохранить поля этикетки для %s: %s", pdf_path, e)


def load_label_payload(pdf_path: str | Path) -> LabelPayload | None:
    path = label_payload_path(pdf_path)
    try:
        if not path.is_file():
            return None
        raw = json.loads(path.read_text(encoding="utf-8"))
        return LabelPayload(
            phone=str(raw.get("phone", "")),
            operator_name=str(raw.get("operator_name", "")),
            time_str=str(raw.get("time_str", "")),
            description=str(raw.get("description", "")),
        )
    except Exception as e:
        logger.warning("Не удалось прочитать поля этикетки %s: %s", path, e)
        return None


# ---------- TSPL/TSPL2 raw ----------

_TSPL_MARKER = b"BITMAP 0,0,57,320,0,"
_TSPL_BITMAP_BYTES = 57 * 320


class _DOC_INFO_1W(ctypes.Structure):
    _fields_ = [
        ("pDocName", wintypes.LPWSTR),
        ("pOutputFile", wintypes.LPWSTR),
        ("pDatatype", wintypes.LPWSTR),
    ]


def _send_raw(printer: str, payload: bytes, job_name: str = "Этикетка VTIHub") -> None:
    """Отправить сырые байты задания в очередь принтера (Winspool, datatype RAW)."""
    winspool = ctypes.WinDLL("winspool.drv", use_last_error=True)
    winspool.OpenPrinterW.argtypes = [
        wintypes.LPWSTR,
        ctypes.POINTER(wintypes.HANDLE),
        ctypes.c_void_p,
    ]
    winspool.OpenPrinterW.restype = wintypes.BOOL
    winspool.StartDocPrinterW.argtypes = [
        wintypes.HANDLE,
        wintypes.DWORD,
        ctypes.POINTER(_DOC_INFO_1W),
    ]
    winspool.StartDocPrinterW.restype = wintypes.DWORD
    winspool.WritePrinter.argtypes = [
        wintypes.HANDLE,
        ctypes.c_void_p,
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
    ]
    winspool.WritePrinter.restype = wintypes.BOOL
    winspool.EndDocPrinter.argtypes = [wintypes.HANDLE]
    winspool.EndDocPrinter.restype = wintypes.BOOL
    winspool.ClosePrinter.argtypes = [wintypes.HANDLE]
    winspool.ClosePrinter.restype = wintypes.BOOL

    handle = wintypes.HANDLE()
    if not winspool.OpenPrinterW(printer, ctypes.byref(handle), None):
        raise PrintError(
            f"не удалось открыть принтер «{printer}» (код {ctypes.get_last_error()})"
        )
    try:
        info = _DOC_INFO_1W(job_name, None, "RAW")
        job_id = winspool.StartDocPrinterW(handle, 1, ctypes.byref(info))
        if job_id == 0:
            raise PrintError(f"спулер не принял задание (код {ctypes.get_last_error()})")
        try:
            buf = ctypes.create_string_buffer(payload, len(payload))
            written = wintypes.DWORD(0)
            if not winspool.WritePrinter(handle, buf, len(payload), ctypes.byref(written)):
                raise PrintError(f"ошибка записи в принтер (код {ctypes.get_last_error()})")
            if written.value != len(payload):
                raise PrintError(
                    f"в принтер записано {written.value} из {len(payload)} байт"
                )
        finally:
            winspool.EndDocPrinter(handle)
    finally:
        winspool.ClosePrinter(handle)


async def _render_tspl(
    labeler: str, payload: LabelPayload, copies: int, prn_path: str
) -> bytes:
    command = [
        labeler,
        "--tspl",
        prn_path,
        "--phone",
        payload.phone,
        "--client",
        payload.operator_name,
        "--time",
        payload.time_str,
        "--description",
        payload.description,
        "--copies",
        str(copies),
    ]
    process = await asyncio.create_subprocess_exec(
        *command,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    try:
        stdout, stderr = await asyncio.wait_for(process.communicate(), timeout=PRINT_TIMEOUT)
    except asyncio.TimeoutError:
        try:
            process.kill()
        except Exception:
            pass
        raise PrintError(f"таймаут подготовки задания печати ({PRINT_TIMEOUT:.0f} с)")

    if process.returncode != 0:
        details = (stderr or stdout or b"").decode(errors="replace").strip()
        raise PrintError(f"labeler вернул код {process.returncode}: {details[:300]}")

    try:
        data = Path(prn_path).read_bytes()
    except OSError as e:
        raise PrintError(f"не удалось прочитать TSPL-задание: {e}")

    _validate_tspl(data)
    return data


def _validate_tspl(data: bytes) -> None:
    if _TSPL_MARKER not in data[:512]:
        raise PrintError("в задании нет BITMAP")
    start = data.index(_TSPL_MARKER) + len(_TSPL_MARKER)
    if len(data) < start + _TSPL_BITMAP_BYTES or b"PRINT " not in data[start + _TSPL_BITMAP_BYTES :]:
        raise PrintError("неполное TSPL-задание")


def _apply_copies(data: bytes, copies: int) -> bytes:
    """Заменить хвост «PRINT 1,1» на нужное число копий."""
    idx = data.rfind(b"PRINT ")
    if idx == -1:
        raise PrintError("в TSPL-задании нет команды PRINT")
    end = data.find(b"\r\n", idx)
    if end == -1:
        end = len(data)
    return data[:idx] + f"PRINT {copies},1".encode("ascii") + data[end:]


def has_labeler(labeler_path: str) -> bool:
    return bool(labeler_path) and os.path.isfile(labeler_path)


async def write_tspl_job(
    labeler_path: str, payload: LabelPayload, target_path: str | Path, copies: int = 1
) -> bool:
    """Сгенерировать TSPL-файл этикетки labeler'ом. False — не вышло (fallback на PDF)."""
    if not has_labeler(labeler_path):
        return False
    try:
        await _render_tspl(labeler_path, payload, copies, str(target_path))
        return True
    except Exception as e:
        logger.error("Не удалось подготовить TSPL-задание %s: %s", target_path, e)
        try:
            os.unlink(target_path)
        except OSError:
            pass
        return False


async def _print_with_tspl(
    labeler: str, printer: str, payload: LabelPayload, copies: int
) -> None:
    fd, prn_path = tempfile.mkstemp(prefix="vtihub_", suffix=".prn")
    os.close(fd)
    try:
        logger.info("Печать TSPL через labeler: %s x%s → %s", payload.phone, copies, printer)
        data = await _render_tspl(labeler, payload, copies, prn_path)
        await asyncio.to_thread(_send_raw, printer, data)
    finally:
        try:
            os.unlink(prn_path)
        except OSError:
            pass


# ---------- PDF fallback (SumatraPDF / PDFXCview) ----------


def _find_sumatra(explicit_path: str = "") -> str | None:
    if explicit_path and Path(explicit_path).is_file():
        return explicit_path
    for candidate in SUMATRA_CANDIDATES:
        if candidate and Path(candidate).is_file():
            return candidate
    return shutil.which("SumatraPDF") or shutil.which("SumatraPDF.exe")


async def _run_command(command: list[str]) -> None:
    process = await asyncio.create_subprocess_exec(
        *command,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    try:
        _, stderr = await asyncio.wait_for(process.communicate(), timeout=PRINT_TIMEOUT)
    except asyncio.TimeoutError:
        try:
            process.kill()
        except Exception:
            pass
        raise PrintError(f"таймаут печати ({PRINT_TIMEOUT:.0f} с)")

    if process.returncode != 0:
        details = stderr.decode(errors="replace").strip()
        raise PrintError(f"код выхода {process.returncode}: {details[:300]}")


async def _print_with_sumatra(sumatra: str, printer: str, pdf_path: str, copies: int) -> None:
    await _run_command(
        [
            sumatra,
            "-print-to",
            printer,
            "-silent",
            "-print-settings",
            # disable-auto-rotation: Sumatra по умолчанию крутит широкую страницу
            # на 90°, из-за чего этикетка 57×40 печатается «книжно».
            # noscale: печать 1:1 без перемасштабирования — иначе драйвер
            # подгоняет страницу под область печати и шрифты «мылятся».
            # dpi=203: разрешение термопринтера (точка печати), это убирает
            # сглаживание при выводе вектора в растр.
            # paper=57mm x 40mm: фиксируем точный размер страницы этикетки.
            # monochrome: принтер термослужит только чёрный.
            f"{copies}x,noscale,disable-auto-rotation,dpi=203,paper=57mm x 40mm,monochrome",
            pdf_path,
        ]
    )


async def _print_with_pdfxview(printer: str, pdf_path: str, copies: int) -> None:
    for _ in range(copies):
        await _run_command(["PDFXCview", "/printto:pages=1", printer, pdf_path])


async def print_pdf(pdf_path: str, copies: int, printer: str, sumatra_path: str = "") -> None:
    sumatra = _find_sumatra(sumatra_path)
    if sumatra:
        logger.info("Печать через SumatraPDF: %s x%s", pdf_path, copies)
        await _print_with_sumatra(sumatra, printer, pdf_path, copies)
        return

    if shutil.which("PDFXCview"):
        logger.info("Печать через PDFXCview: %s x%s", pdf_path, copies)
        await _print_with_pdfxview(printer, pdf_path, copies)
        return

    raise PrintError("не найден SumatraPDF или PDFXCview")


async def print_ticket(
    pdf_path: str,
    copies: int,
    printer: str,
    *,
    sumatra_path: str = "",
    labeler_path: str = "",
    payload: LabelPayload | None = None,
) -> None:
    """Напечатать этикетку: TSPL через labeler, иначе fallback PDF через SumatraPDF."""
    if payload is None:
        payload = load_label_payload(pdf_path)

    if payload is not None and labeler_path and os.path.isfile(labeler_path):
        await _print_with_tspl(labeler_path, printer, payload, copies)
        return

    await print_pdf(pdf_path, copies, printer, sumatra_path)


async def _finish_status(temp_msg: Message | None, success: bool) -> None:
    if not temp_msg:
        return
    try:
        await temp_msg.edit_text("✅ Готово!" if success else "❌ Ошибка печати")
        await asyncio.sleep(0.5)
        await temp_msg.delete()
    except TelegramBadRequest as e:
        logger.debug("Сообщение уже отсутствует при удалении: %s", e)
    except Exception as e:
        logger.error("Не удалось удалить сервисное сообщение %s: %s", temp_msg.message_id, e)


def register_print_handler(
    dp,
    printer_name: str,
    cache_dir: Path,
    sumatra_path: str = "",
    labeler_path: str = "",
) -> None:
    @dp.callback_query(F.data.startswith("print_ticket"))
    async def print_ticket_handler(callback: CallbackQuery, bot: Bot):
        if not callback.data:
            return

        user_id = callback.from_user.id
        copies = _copies_from_callback(callback.data)

        try:
            await callback.answer(f"Печать: {copies} шт. 🖨️")
        except TelegramBadRequest:
            logger.warning("Клик от %s устарел.", user_id)
        except Exception as e:
            logger.error("Не удалось ответить на callback: %s", e)

        if not callback.message or not isinstance(callback.message, Message):
            return

        document = callback.message.document
        if not document:
            await bot.send_message(user_id, "❌ Документ не найден.")
            return

        if not printer_name:
            await bot.send_message(user_id, "❌ Принтер не настроен.")
            return

        temp_msg: Message | None = None
        try:
            temp_msg = await bot.send_message(user_id, "⌛ Печать...")
        except Exception as e:
            logger.warning("Не удалось отправить статусное сообщение пользователю %s: %s", user_id, e)

        # Никогда не доверяем имени файла из Telegram: только basename внутри кэша.
        file_name = os.path.basename(document.file_name or f"ticket_{document.file_id}")
        cached_path = os.path.abspath(os.path.join(cache_dir, file_name))

        success = False
        try:
            if file_name.lower().endswith(".prn"):
                # Новая заявка: в сообщении лежит готовое TSPL-задание.
                data: bytes | None = None
                if os.path.exists(cached_path):
                    try:
                        data = await asyncio.to_thread(Path(cached_path).read_bytes)
                    except OSError:
                        data = None
                if data is None:
                    downloaded = await bot.download(document)
                    if downloaded is None:
                        raise PrintError("не удалось скачать TSPL-задание из Telegram")
                    data = downloaded.read()
                    try:
                        Path(cached_path).write_bytes(data)
                    except OSError as e:
                        logger.warning("Не удалось сохранить %s в кэш: %s", file_name, e)

                _validate_tspl(data)
                job = _apply_copies(data, copies)
                logger.info("Печать TSPL: %s x%s → %s", file_name, copies, printer_name)
                async with PRINT_LOCK:
                    await asyncio.to_thread(_send_raw, printer_name, job)
                success = True
            else:
                # Старые заявки: PDF (при наличии рядом .json — TSPL через labeler).
                payload = load_label_payload(cached_path)
                use_tspl = payload is not None and has_labeler(labeler_path)
                if not use_tspl and not os.path.exists(cached_path):
                    await bot.download(document, destination=cached_path)
                    logger.info("Файл %s загружен в кеш.", file_name)

                async with PRINT_LOCK:
                    await print_ticket(
                        cached_path,
                        copies,
                        printer_name,
                        sumatra_path=sumatra_path,
                        labeler_path=labeler_path,
                        payload=payload,
                    )
                success = True
        except PrintError as e:
            logger.error("Ошибка печати %s: %s", file_name, e)
            await bot.send_message(user_id, "❌ Не удалось напечатать. Проверьте принтер.")
        except Exception as e:
            logger.error("Ошибка печати: %s", e, exc_info=True)
            await bot.send_message(user_id, "❌ Ошибка при отправке на принтер.")
        finally:
            await _finish_status(temp_msg, success)
