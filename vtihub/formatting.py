"""Phone formatting, hashtag generation and HTML escaping."""

from __future__ import annotations

import html
import re


def format_phone_number(phone_str: str) -> str:
    """Format a raw phone string into a readable RU format.

    ``+71234567890`` -> ``+7 (123) 456-78-90``
    ``81234567890``  -> ``8 (123) 456-78-90``
    """
    if not phone_str or phone_str == "N/A":
        return "N/A"

    cleaned_phone = re.sub(r"[^\d+]", "", phone_str)

    if cleaned_phone.startswith("+7") and len(cleaned_phone) == 12:
        return (
            f"{cleaned_phone[:2]} ({cleaned_phone[2:5]}) "
            f"{cleaned_phone[5:8]}-{cleaned_phone[8:10]}-{cleaned_phone[10:12]}"
        )
    if cleaned_phone.startswith("8") and len(cleaned_phone) == 11:
        return (
            f"{cleaned_phone[0]} ({cleaned_phone[1:4]}) "
            f"{cleaned_phone[4:7]}-{cleaned_phone[7:9]}-{cleaned_phone[9:11]}"
        )
    return phone_str


def get_phone_hashtag(phone_str: str) -> str:
    """Build clickable hashtags from the last 2, 3 and 4 digits of a phone number."""
    if not phone_str or phone_str == "N/A":
        return ""

    digits_only = re.sub(r"\D", "", phone_str)
    if not digits_only:
        return ""

    tags: list[str] = []
    if len(digits_only) >= 4:
        tags.append(f"#t{digits_only[-4:]}")
    if len(digits_only) >= 3:
        tags.append(f"#t{digits_only[-3:]}")
    if len(digits_only) >= 2:
        tags.append(f"#t{digits_only[-2:]}")
    if len(digits_only) == 1:
        tags.append(f"#t{digits_only}")

    return "  |  ".join(tags)


def escape_html(text: object) -> str:
    """Escape user-supplied text for Telegram HTML and ReportLab paragraphs."""
    return html.escape(str(text), quote=False)
