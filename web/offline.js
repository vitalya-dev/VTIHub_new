const phoneInput = document.getElementById("phone");
const deviceModelInput = document.getElementById("deviceModel");
const issueDescriptionInput = document.getElementById("issueDescription");
const accessoriesInput = document.getElementById("accessories");
const statusBox = document.getElementById("status");
const printButtons = Array.from(document.querySelectorAll(".print-btn"));
const accessoryButtons = Array.from(
	document.querySelectorAll(".accessory-btn"),
);

function setStatus(text, state) {
	statusBox.textContent = text;
	statusBox.className = "status" + (state ? " is-" + state : "");
}

function setBusy(busy) {
	printButtons.forEach((button) => {
		button.disabled = busy;
	});
}

function validatePhone(phone) {
	const trimmedPhone = phone.trim();
	if (trimmedPhone === "") {
		return "Пожалуйста, введите номер телефона.";
	}
	if (!/^(8\d{10}|\+7\d{10})$/.test(trimmedPhone)) {
		return "Неверный формат. Номер должен быть вида 8XXXXXXXXXX или +7XXXXXXXXXX (без пробелов и дефисов).";
	}
	return "";
}

function addAccessory(event) {
	const accessoryText = event.target.dataset.accessory;
	if (!accessoryText) return;

	const currentValue = accessoriesInput.value.trim();
	if (currentValue === "") {
		accessoriesInput.value = accessoryText;
	} else {
		const accessories = currentValue
			.split(",")
			.map((item) => item.trim().toLowerCase());
		if (!accessories.includes(accessoryText.toLowerCase())) {
			accessoriesInput.value += ", " + accessoryText;
		}
	}
	accessoriesInput.focus();
}

function buildDescription() {
	const deviceModel = deviceModelInput.value.trim();
	const issueDescription = issueDescriptionInput.value.trim();
	const accessories = accessoriesInput.value.trim();

	let description = `${deviceModel}. ${issueDescription}`;
	description += accessories
		? `. ${accessories}`
		: ". Без комплектации";
	return description;
}

async function printTicket(copies) {
	const phone = phoneInput.value;
	const deviceModel = deviceModelInput.value.trim();
	const issueDescription = issueDescriptionInput.value.trim();

	const phoneError = validatePhone(phone);
	if (phoneError) {
		setStatus(phoneError, "error");
		phoneInput.focus();
		return;
	}

	if (deviceModel === "") {
		setStatus("Пожалуйста, введите модель техники.", "error");
		deviceModelInput.focus();
		return;
	}

	if (issueDescription === "") {
		setStatus("Пожалуйста, опишите характер неисправности.", "error");
		issueDescriptionInput.focus();
		return;
	}

	setBusy(true);
	setStatus("⌛ Отправляю на печать...", "pending");

	try {
		const response = await fetch("/api/print", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({
				phone,
				description: buildDescription(),
				copies,
			}),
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

accessoryButtons.forEach((button) => {
	button.addEventListener("click", addAccessory);
});
