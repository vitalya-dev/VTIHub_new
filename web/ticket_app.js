const WORKER_URL = "https://vtihub.vitalya-dev.workers.dev";

// Initialize Telegram Web App interactions
if (typeof Telegram !== "undefined" && Telegram.WebApp) {
	Telegram.WebApp.ready();
	Telegram.WebApp.onEvent("themeChanged", function () {
		console.log("Theme changed:", Telegram.WebApp.themeParams);
	});
}

function validatePhone(phone) {
	const trimmedPhone = phone.trim();
	if (trimmedPhone === "") {
		return {
			isValid: false,
			message: "Пожалуйста, введите номер телефона.",
		};
	}
	const specificFormatRegex = /^(8\d{10}|\+7\d{10})$/;
	if (specificFormatRegex.test(trimmedPhone)) {
		return { isValid: true, message: "" };
	} else {
		return {
			isValid: false,
			message:
				"Неверный формат. Номер должен быть вида 8XXXXXXXXXX или +7XXXXXXXXXX (без пробелов и дефисов).",
		};
	}
}

// Refactored addAccessory to be an event handler
function addAccessory(event) {
	const accessoryText = event.target.dataset.accessory; // Get text from data-attribute
	if (!accessoryText) return; // Safety check

	const accessoriesInput = document.getElementById("accessories");
	const currentValue = accessoriesInput.value.trim();

	if (currentValue === "") {
		accessoriesInput.value = accessoryText;
	} else {
		// Check if the accessory (case-insensitive) is already included
		const accessoriesArray = currentValue
			.split(",")
			.map((item) => item.trim().toLowerCase());
		if (
			!accessoriesArray.includes(accessoryText.toLowerCase())
		) {
			accessoriesInput.value += ", " + accessoryText;
		}
	}
	accessoriesInput.focus();
}

function validateDescription(description) {
	// This function was present but not used in sendData validation directly
	return description.trim() !== "";
}

function sendData() {
	const phoneInput = document.getElementById("phone");
	const deviceModelInput = document.getElementById("deviceModel");
	const issueDescriptionInput =
		document.getElementById("issueDescription");
	const accessoriesInput = document.getElementById("accessories");
	const errorMessage = document.getElementById("error-message");

	const phone = phoneInput.value;
	const deviceModel = deviceModelInput.value.trim();
	const issueDescription = issueDescriptionInput.value.trim();
	const accessories = accessoriesInput.value.trim();

	errorMessage.textContent = "";

	const phoneValidationResult = validatePhone(phone);
	if (!phoneValidationResult.isValid) {
		errorMessage.textContent = phoneValidationResult.message;
		phoneInput.focus();
		return;
	}

	if (deviceModel === "") {
		errorMessage.textContent =
			"Пожалуйста, введите модель техники.";
		deviceModelInput.focus();
		return;
	}

	if (!validateDescription(issueDescription)) {
		errorMessage.textContent =
			"Пожалуйста, опишите характер неисправности.";
		issueDescriptionInput.focus();
		return;
	}

	if (typeof Telegram === "undefined" || !Telegram.WebApp) {
		errorMessage.textContent =
			"Веб-приложение Telegram недоступно.";
		return;
	}

	let combinedDescription = `${deviceModel}. ${issueDescription}`;

	if (accessories) {
		combinedDescription += `. ${accessories}`;
	} else {
		combinedDescription += `. Без комплектации`;
	}

	const data = {
		phone: phone,
		description: combinedDescription,
		app_origin: "ticket_app",
	};

	// --- ЛОГИКА: Сохранение в историю с проверкой на дубликаты ---
	try {
		let history = [];
		const savedHistory = localStorage.getItem("ticketHistory");
		if (savedHistory) {
			history = JSON.parse(savedHistory);
		}

		const newTicket = {
			id: Date.now(),
			date: new Date().toLocaleString("ru-RU", {
				day: "2-digit",
				month: "2-digit",
				year: "2-digit",
				hour: "2-digit",
				minute: "2-digit",
			}),
			phone: phone,
			deviceModel: deviceModel,
			issueDescription: issueDescription,
			accessories: accessories,
			combinedDescription: combinedDescription,
		};

		// Проверяем, есть ли уже записи, и совпадает ли новая с самой последней
		let isDuplicate = false;
		if (history.length > 0) {
			const lastTicket = history[0];
			// Сравниваем основные поля
			if (
				lastTicket.phone === newTicket.phone &&
				lastTicket.deviceModel === newTicket.deviceModel &&
				lastTicket.issueDescription ===
					newTicket.issueDescription &&
				lastTicket.accessories === newTicket.accessories
			) {
				isDuplicate = true; // Нашли 100% совпадение с последней заявкой
			}
		}

		// Сохраняем только если это не дубликат последней заявки
		if (!isDuplicate) {
			history.unshift(newTicket);

			if (history.length > 20) {
				history.pop();
			}

			localStorage.setItem(
				"ticketHistory",
				JSON.stringify(history),
			);
		}
	} catch (e) {
		console.error("Ошибка при сохранении истории:", e);
	}
	// --------------------------------------------------------

	Telegram.WebApp.sendData(JSON.stringify(data));
	Telegram.WebApp.close();
}

function goBack() {
	if (typeof Telegram !== "undefined" && Telegram.WebApp) {
		Telegram.WebApp.close();
	} else {
		try {
			window.history.back();
		} catch (e) {
			console.error("Cannot go back:", e);
			// Fallback: maybe show a message or disable the button
			const errorMessage =
				document.getElementById("error-message");
			if (errorMessage)
				errorMessage.textContent =
					"Не удается вернуться назад.";
		}
	}
}

function renderHistory() {
	const historyList = document.getElementById("historyList");
	historyList.innerHTML = ""; // Очищаем текущий список перед отрисовкой

	try {
		const savedHistory = localStorage.getItem("ticketHistory");
		if (!savedHistory) {
			historyList.innerHTML =
				'<div class="empty-history">История пуста</div>';
			return;
		}

		const history = JSON.parse(savedHistory);

		if (history.length === 0) {
			historyList.innerHTML =
				'<div class="empty-history">История пуста</div>';
			return;
		}

		// Проходимся по каждой сохраненной заявке и создаем для нее карточку
		history.forEach(function (ticket, index) {
			const itemDiv = document.createElement("div");
			itemDiv.className = "history-item";
			itemDiv.dataset.index = index;

			// Обработчик клика для загрузки данных в форму
			itemDiv.addEventListener("click", function () {
				loadTicketFromHistory(index);
			});

			const dateDiv = document.createElement("div");
			dateDiv.className = "history-date";
			// ИЗМЕНЕНИЕ ЗДЕСЬ: Добавили номер телефона рядом с датой
			dateDiv.textContent = `${ticket.date} • 📞 ${ticket.phone}`;

			const textDiv = document.createElement("div");
			textDiv.className = "history-text";
			textDiv.textContent = ticket.combinedDescription;

			itemDiv.appendChild(dateDiv);
			itemDiv.appendChild(textDiv);

			historyList.appendChild(itemDiv);
		});
	} catch (e) {
		console.error("Ошибка при чтении истории:", e);
		historyList.innerHTML =
			'<div class="empty-history">Ошибка загрузки истории</div>';
	}
}

function openHistoryModal() {
	renderHistory(); // Сначала достаем и рисуем список
	document.getElementById("historyModal").classList.add("active"); // Затем показываем само окно
}

function closeHistoryModal() {
	document
		.getElementById("historyModal")
		.classList.remove("active"); // Прячем окно
}

function loadTicketFromHistory(index) {
	try {
		const savedHistory = localStorage.getItem("ticketHistory");
		if (!savedHistory) return;

		const history = JSON.parse(savedHistory);
		const ticket = history[index];

		if (ticket) {
			// Подставляем сохраненные значения обратно в поля ввода
			document.getElementById("phone").value =
				ticket.phone || "";
			document.getElementById("deviceModel").value =
				ticket.deviceModel || "";
			document.getElementById("issueDescription").value =
				ticket.issueDescription || "";
			document.getElementById("accessories").value =
				ticket.accessories || "";

			// Закрываем модальное окно после выбора заявки
			closeHistoryModal();
		}
	} catch (e) {
		console.error("Ошибка при загрузке заявки из истории:", e);
	}
}

function clearHistory() {
	// Спрашиваем подтверждение перед удалением (чтобы случайно не стереть)
	if (
		confirm("Вы уверены, что хотите очистить историю заявок?")
	) {
		localStorage.removeItem("ticketHistory"); // Удаляем из памяти
		renderHistory(); // Сразу перерисовываем интерфейс (покажет "История пуста")
	}
}

// --- Event Listener Setup ---
document.addEventListener("DOMContentLoaded", function () {
	const cancelBtn = document.querySelector(".cancel-btn");
	if (cancelBtn) {
		cancelBtn.addEventListener("click", goBack);
	}

	const sendBtn = document.querySelector(".send-btn");
	if (sendBtn) {
		sendBtn.addEventListener("click", sendData);
	}

	const accessoryBtns =
		document.querySelectorAll(".accessory-btn");
	accessoryBtns.forEach((button) => {
		button.addEventListener("click", addAccessory);
	});

	const openHistoryBtn =
		document.getElementById("openHistoryBtn");
	if (openHistoryBtn) {
		openHistoryBtn.addEventListener("click", openHistoryModal);
	}

	const closeHistoryBtn =
		document.getElementById("closeHistoryBtn");
	if (closeHistoryBtn) {
		closeHistoryBtn.addEventListener(
			"click",
			closeHistoryModal,
		);
	}

	const historyModal = document.getElementById("historyModal");
	if (historyModal) {
		historyModal.addEventListener("click", function (event) {
			if (event.target === historyModal) {
				closeHistoryModal();
			}
		});
	}

	const clearHistoryBtn =
		document.getElementById("clearHistoryBtn");
	if (clearHistoryBtn) {
		clearHistoryBtn.addEventListener("click", clearHistory);
	}

	// Запуск проверки статуса бота при загрузке
	checkBotStatus();
	// Установка интервала для проверки каждые 30 секунд (30000 мс)
	setInterval(checkBotStatus, 30000);
});

// Функция для проверки статуса бота
async function checkBotStatus() {
	const statusElement = document.getElementById("botStatus");
	if (!statusElement) return;

	try {
		const response = await fetch(`${WORKER_URL}/status`);
		if (!response.ok) {
			throw new Error("Network response was not ok");
		}
		const data = await response.json();

		statusElement.classList.remove("online", "offline");

		if (data.online) {
			statusElement.classList.add("online");
			statusElement.setAttribute("title", "Бот в сети");
			statusElement.setAttribute(
				"aria-label",
				"Статус бота: В сети",
			);
		} else {
			statusElement.classList.add("offline");
			statusElement.setAttribute("title", "Бот не в сети");
			statusElement.setAttribute(
				"aria-label",
				"Статус бота: Не в сети",
			);
		}
	} catch (error) {
		console.error("Ошибка при проверке статуса бота:", error);
		statusElement.classList.remove("online", "offline");
		statusElement.setAttribute(
			"title",
			"Ошибка проверки статуса",
		);
		statusElement.setAttribute(
			"aria-label",
			"Статус бота: Ошибка проверки",
		);
	}
}

