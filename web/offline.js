const phoneInput = document.getElementById("phone");
const descriptionInput = document.getElementById("description");
const statusBox = document.getElementById("status");
const printButtons = Array.from(document.querySelectorAll(".print-btn"));

function setStatus(text, state) {
	statusBox.textContent = text;
	statusBox.className = "status" + (state ? " is-" + state : "");
}

function setBusy(busy) {
	printButtons.forEach((button) => {
		button.disabled = busy;
	});
}

function normalizePhone(phone) {
	return phone.replace(/[^\d+]/g, "");
}

function validate(phone) {
	const digits = phone.replace(/\D/g, "");
	if (digits.length < 10) {
		return "Введите номер телефона (10–11 цифр).";
	}
	return "";
}

async function printTicket(copies) {
	const phone = normalizePhone(phoneInput.value.trim());
	const description = descriptionInput.value.trim();

	const phoneError = validate(phone);
	if (phoneError) {
		setStatus(phoneError, "error");
		phoneInput.focus();
		return;
	}

	setBusy(true);
	setStatus("⌛ Отправляю на печать...", "pending");

	try {
		const response = await fetch("/api/print", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ phone, description, copies }),
		});

		let data = null;
		try {
			data = await response.json();
		} catch (_) {
			// Пустой или не-JSON ответ — покажем общий текст ошибки.
		}

		if (response.ok && data && data.ok) {
			setStatus(`✅ Напечатано: ${data.copies} шт.`, "success");
		} else {
			const message =
				(data && data.error) || `Ошибка печати (HTTP ${response.status}).`;
			setStatus(`❌ ${message}`, "error");
		}
	} catch (error) {
		setStatus("❌ Нет связи с сервером печати. Он запущен?", "error");
	} finally {
		setBusy(false);
	}
}

printButtons.forEach((button) => {
	button.addEventListener("click", () => {
		const copies = Number(button.dataset.copies) || 1;
		printTicket(copies);
	});
});
