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

FONT_REGULAR_TERMINUS_PATH = str(BASE_DIR / "assets" / "terminus.ttf")
FONT_BOLD_TERMINUS_PATH = str(BASE_DIR / "assets" / "terminus.ttf")

# По умолчанию теперь используем Terminus — он лучше всего отображается
# на термопринтерах (пиксельная ситока, нет «мыла»).
FONT_NAME = "Terminus"
FONT_BOLD_NAME = "Terminus-Bold"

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

# Геометрия этикетки. Менять размеры — только здесь.
LABEL_WIDTH = 57 * mm
LABEL_HEIGHT = 40 * mm
HEADER_HEIGHT = 14 * mm
HEADER_BOTTOM = LABEL_HEIGHT - HEADER_HEIGHT
QR_SIZE = 13 * mm
QR_LEFT = 1.5 * mm
QR_BOTTOM = HEADER_BOTTOM + (HEADER_HEIGHT - QR_SIZE) / 2
HEADER_TEXT_X = 15 * mm
FRAME_PADDING_X = 2 * mm
FRAME_PADDING_Y = 1 * mm
INFO_FONT_SIZES = (9, 8, 7, 6)


def _ensure_fonts() -> bool:
    """Register bundled fonts once; return False when the files are missing."""
    global _fonts_registered
    if _fonts_registered:
        return True
    try:
        pdfmetrics.registerFont(TTFont(FONT_NAME, FONT_REGULAR_TERMINUS_PATH))
        pdfmetrics.registerFont(TTFont(FONT_BOLD_NAME, FONT_BOLD_TERMINUS_PATH))
        pdfmetrics.registerFontFamily(FONT_NAME, normal=FONT_NAME, bold=FONT_BOLD_NAME)
        _fonts_registered = True
        return True
    except Exception as e:
        logger.error("ОШИБКА: Файлы шрифтов Terminus не найдены! Детали: %s", e)
        return False


def _escape(value: object) -> str:
    return html.escape(str(value), quote=False)


def _draw_header(canvas, doc, phone: str) -> None:
    canvas.saveState()

    header_text_elements: list[Flowable] = [
        Paragraph("<b>ООО «ВТИ»</b>", STYLE_HEADER_TITLE),
        Paragraph("ул Советская 26, г. Керчь", STYLE_HEADER_TEXT),
        Paragraph("8 (978) 762-89-67", STYLE_HEADER_TEXT),
    ]

    clean_phone = "".join(c for c in phone if c.isdigit() or c == "+")
    if not clean_phone:
        clean_phone = phone

    qr_code = qr.QrCodeWidget(clean_phone)
    bounds = qr_code.getBounds()
    qr_w = bounds[2] - bounds[0]
    qr_h = bounds[3] - bounds[1]

    transform = [QR_SIZE / qr_w, 0, 0, QR_SIZE / qr_h, 0, 0]
    drawing = Drawing(QR_SIZE, QR_SIZE, transform=transform)
    drawing.add(qr_code)
    drawing.drawOn(canvas, QR_LEFT, QR_BOTTOM)

    header_frame = Frame(
        HEADER_TEXT_X,
        HEADER_BOTTOM,
        LABEL_WIDTH - HEADER_TEXT_X,
        HEADER_HEIGHT,
        leftPadding=1 * mm,
        bottomPadding=0,
        rightPadding=1 * mm,
        topPadding=1 * mm,
        showBoundary=0,
    )
    header_frame.addFromList(header_text_elements, canvas)

    canvas.setLineWidth(0.5)
    canvas.line(0, HEADER_BOTTOM, LABEL_WIDTH, HEADER_BOTTOM)
    canvas.restoreState()


def _paragraph_height(paragraph: Paragraph, width: float) -> float:
    _, height = paragraph.wrap(width, 1_000_000)
    return height


def _fit_description(description: str, avail_width: float, max_height: float) -> Paragraph:
    """Pick the largest info font size that fits, otherwise truncate at the smallest."""
    for size in INFO_FONT_SIZES:
        style = ParagraphStyle(
            f"InfoStyle{size}",
            parent=STYLE_INFO,
            fontSize=size,
            leading=size + 0.5,
        )
        paragraph = Paragraph(f"<b>Описание:</b> {_escape(description)}", style)
        if _paragraph_height(paragraph, avail_width) <= max_height:
            return paragraph

    size = INFO_FONT_SIZES[-1]
    style = ParagraphStyle(
        f"InfoStyle{size}", parent=STYLE_INFO, fontSize=size, leading=size + 0.5
    )
    text = str(description)
    best = ""
    low, high = 0, len(text)
    while low <= high:
        middle = (low + high) // 2
        candidate = text[:middle].rstrip()
        if middle < len(text):
            candidate += "…"
        paragraph = Paragraph(f"<b>Описание:</b> {_escape(candidate)}", style)
        if _paragraph_height(paragraph, avail_width) <= max_height:
            best = candidate
            low = middle + 1
        else:
            high = middle - 1

    return Paragraph(f"<b>Описание:</b> {_escape(best)}", style)


def create_label(
    filename: str = "label_output.pdf",
    operator_name: str = "Unknown",
    phone: str = "N/A",
    time_str: str = "N/A",
    description: str = "No description",
) -> str | None:
    """Generate a single-page PDF label and return its path, or ``None`` on failure."""
    if not _ensure_fonts():
        return None

    width = LABEL_WIDTH
    height = LABEL_HEIGHT

    doc = BaseDocTemplate(filename, pagesize=(width, height))

    frame = Frame(
        0,
        0,
        width,
        HEADER_BOTTOM,
        leftPadding=FRAME_PADDING_X,
        bottomPadding=FRAME_PADDING_Y,
        rightPadding=FRAME_PADDING_X,
        topPadding=FRAME_PADDING_Y,
        showBoundary=0,
    )

    template = PageTemplate(
        id="LabelTemplate",
        frames=[frame],
        onPage=lambda canvas, doc: _draw_header(canvas, doc, phone),
    )
    doc.addPageTemplates([template])

    avail_width = width - 2 * FRAME_PADDING_X
    avail_height = HEADER_BOTTOM - 2 * FRAME_PADDING_Y

    phone_paragraph = Paragraph(f"<b>{_escape(phone)}</b>", STYLE_PHONE)
    operator_paragraph = Paragraph(f"<b>Принял(а):</b> {_escape(operator_name)}", STYLE_INFO)
    time_paragraph = Paragraph(f"<b>Время:</b> {_escape(time_str)}", STYLE_INFO)

    fixed_height = (
        _paragraph_height(phone_paragraph, avail_width)
        + STYLE_PHONE.spaceAfter
        + _paragraph_height(operator_paragraph, avail_width)
        + _paragraph_height(time_paragraph, avail_width)
    )
    description_paragraph = _fit_description(
        description, avail_width, max(0, avail_height - fixed_height)
    )

    story: list[Flowable] = [
        phone_paragraph,
        operator_paragraph,
        time_paragraph,
        description_paragraph,
    ]

    try:
        doc.build(story)
        logger.info("Успех! Этикетка сохранена как %s", filename)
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

    result_file = create_label(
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
