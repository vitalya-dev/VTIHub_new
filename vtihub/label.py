"""PDF label generator (57x40 mm thermal label with a QR code)."""

from __future__ import annotations

import html
import logging
import os
from pathlib import Path

from reportlab.graphics.barcode import qr
from reportlab.graphics.shapes import Drawing
from reportlab.lib.enums import TA_CENTER, TA_LEFT
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (
    BaseDocTemplate,
    Flowable,
    Frame,
    PageTemplate,
    Paragraph,
)

logger = logging.getLogger(__name__)

BASE_DIR = Path(__file__).resolve().parent
FONT_REGULAR_PATH = str(BASE_DIR / "assets" / "consola.ttf")
FONT_BOLD_PATH = str(BASE_DIR / "assets" / "consolab.ttf")
FONT_NAME = "Consolas"
FONT_BOLD_NAME = "Consolas-Bold"

_fonts_registered = False

# Styles are constant, so build them once at import time.
STYLE_HEADER_TITLE = ParagraphStyle(
    "HeaderTitle", fontName=FONT_NAME, fontSize=11, leading=11, alignment=TA_LEFT
)
STYLE_HEADER_TEXT = ParagraphStyle(
    "HeaderText", fontName=FONT_NAME, fontSize=7, leading=7.5, alignment=TA_LEFT
)
STYLE_PHONE = ParagraphStyle(
    "PhoneStyle", fontName=FONT_NAME, fontSize=14, alignment=TA_CENTER, spaceAfter=2 * mm
)
STYLE_INFO = ParagraphStyle("InfoStyle", fontName=FONT_NAME, fontSize=9, leading=9)


def _ensure_fonts() -> bool:
    """Register bundled fonts once; return False when the files are missing."""
    global _fonts_registered
    if _fonts_registered:
        return True
    try:
        pdfmetrics.registerFont(TTFont(FONT_NAME, FONT_REGULAR_PATH))
        pdfmetrics.registerFont(TTFont(FONT_BOLD_NAME, FONT_BOLD_PATH))
        pdfmetrics.registerFontFamily(FONT_NAME, normal=FONT_NAME, bold=FONT_BOLD_NAME)
        _fonts_registered = True
        return True
    except Exception as e:
        logger.error("ОШИБКА: Файлы шрифтов 'consola.ttf' или 'consolab.ttf' не найдены! Детали: %s", e)
        return False


def _escape(value: object) -> str:
    return html.escape(str(value), quote=False)


def _draw_header(canvas, doc, phone: str, width: float) -> None:
    canvas.saveState()

    header_text_elements: list[Flowable] = [
        Paragraph("<b>ООО «ВТИ»</b>", STYLE_HEADER_TITLE),
        Paragraph("ул Советская 26, г. Керчь", STYLE_HEADER_TEXT),
        Paragraph("8 (978) 762-89-67", STYLE_HEADER_TEXT),
    ]

    # Фрейм для QR-кода, выровнен по одной линии с текстом шапки.
    qr_frame = Frame(
        0 * mm,
        29 * mm,
        12 * mm,
        11 * mm,
        leftPadding=2 * mm,
        bottomPadding=0,
        rightPadding=0,
        topPadding=1 * mm,
        showBoundary=0,
    )

    clean_phone = "".join(c for c in phone if c.isdigit() or c == "+")
    if not clean_phone:
        clean_phone = phone

    qr_code = qr.QrCodeWidget(clean_phone)
    bounds = qr_code.getBounds()
    qr_w = bounds[2] - bounds[0]
    qr_h = bounds[3] - bounds[1]

    target_size = 10 * mm
    transform = [target_size / qr_w, 0, 0, target_size / qr_h, 0, 0]
    drawing = Drawing(target_size, target_size, transform=transform)
    drawing.add(qr_code)
    qr_frame.addFromList([drawing], canvas)

    header_frame = Frame(
        12 * mm,
        29 * mm,
        width - 12 * mm,
        11 * mm,
        leftPadding=2 * mm,
        bottomPadding=0,
        rightPadding=2 * mm,
        topPadding=1 * mm,
        showBoundary=0,
    )
    header_frame.addFromList(header_text_elements, canvas)

    canvas.setLineWidth(0.5)
    canvas.line(0 * mm, 29 * mm, width, 29 * mm)
    canvas.restoreState()


def create_multipage_label(
    filename: str = "label_output.pdf",
    operator_name: str = "Unknown",
    phone: str = "N/A",
    time_str: str = "N/A",
    description: str = "No description",
) -> str | None:
    """Generate a PDF label and return its path, or ``None`` on failure."""
    if not _ensure_fonts():
        return None

    width = 57 * mm
    height = 40 * mm

    doc = BaseDocTemplate(filename, pagesize=(width, height))

    frame = Frame(
        0,
        0,
        width,
        29 * mm,
        leftPadding=2 * mm,
        bottomPadding=1 * mm,
        rightPadding=2 * mm,
        topPadding=1 * mm,
        showBoundary=0,
    )

    template = PageTemplate(
        id="LabelTemplate",
        frames=[frame],
        onPage=lambda canvas, doc: _draw_header(canvas, doc, phone, width),
    )
    doc.addPageTemplates([template])

    story: list[Flowable] = [
        Paragraph(f"<b>{_escape(phone)}</b>", STYLE_PHONE),
        Paragraph(f"<b>Принял(а):</b> {_escape(operator_name)}", STYLE_INFO),
        Paragraph(f"<b>Время:</b> {_escape(time_str)}", STYLE_INFO),
        Paragraph(f"<b>Описание:</b> {_escape(description)}", STYLE_INFO),
    ]

    try:
        doc.build(story)
        logger.info("Успех! Многостраничная этикетка сохранена как %s", filename)
        return filename
    except Exception as e:
        logger.error("Ошибка при создании PDF: %s", e)
        return None


# ==========================================
# БЛОК ДЛЯ ОТЛАДКИ (DEBUG)
# ==========================================
if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    logger.info("Запуск тестовой генерации этикетки с QR-кодом...")

    test_description = (
        "Ноутбук не включается. При нажатии на кнопку питания мигает индикатор 3 раза. "
        "Клиент просит сохранить все данные с диска D:, особенно папку с фотографиями. "
        "Также нужно почистить систему охлаждения и заменить термопасту."
    )

    result_file = create_multipage_label(
        filename="test_label.pdf",
        operator_name="Иван Иванов",
        phone="+7 (999) 123-45-67",
        time_str="14:30 15.05.2024",
        description=test_description,
    )

    if result_file:
        logger.info("Тест пройден! Файл успешно создан: %s", os.path.abspath(result_file))
        logger.info("Открой PDF и проверь: в левом верхнем углу должен быть QR-код.")
        logger.info("Попробуй отсканировать его камерой телефона — должен появиться номер +79991234567.")
    else:
        logger.error("Тест провален. Файл не был создан. Проверь наличие шрифтов!")
