const WORKER_URL = "https://vtihub.vitalya-dev.workers.dev";

if (typeof Telegram !== "undefined" && Telegram.WebApp) {
	Telegram.WebApp.ready();
}

const MAX_ITEMS = 64;
const MAX_QTY = 9999;
const MAX_NAME_LEN = 150;
const HISTORY_KEY = "actHistory";
const HISTORY_LIMIT = 20;

let actItems = [];

function readActHistory() {
	try {
		const raw = localStorage.getItem(HISTORY_KEY);
		if (!raw) return [];
		const parsed = JSON.parse(raw);
		return Array.isArray(parsed) ? parsed : [];
	} catch (e) {
		console.error("Ошибка чтения истории актов:", e);
		return [];
	}
}

function writeActHistory(history) {
	try {
		localStorage.setItem(HISTORY_KEY, JSON.stringify(history));
	} catch (e) {
		console.error("Ошибка сохранения истории актов:", e);
	}
}

function saveActToHistory() {
	if (actItems.length === 0) return;
	const items = actItems.map(function (item) {
		return {
			name: item.name,
			qty: item.qty,
			priceKop: item.priceKop,
		};
	});
	const history = readActHistory();
	if (history.length > 0) {
		const last = history[0];
		if (
			Array.isArray(last.items) &&
			JSON.stringify(last.items) === JSON.stringify(items)
		) {
			return;
		}
	}
	const totalKop = items.reduce(function (sum, item) {
		return sum + item.qty * item.priceKop;
	}, 0);
	history.unshift({
		id: Date.now(),
		date: formatNow(),
		items: items,
		totalKop: totalKop,
	});
	if (history.length > HISTORY_LIMIT) {
		history.length = HISTORY_LIMIT;
	}
	writeActHistory(history);
}

function loadActHistoryEntry(index) {
	const history = readActHistory();
	const entry = history[index];
	if (!entry || !Array.isArray(entry.items)) return;
	actItems = entry.items
		.filter(function (item) {
			return item && item.name && item.qty >= 1 && item.priceKop >= 0;
		})
		.map(function (item) {
			return {
				name: String(item.name),
				qty: parseInt(item.qty, 10),
				priceKop: parseInt(item.priceKop, 10),
			};
		});
	renderItems();
	closeActHistoryModal();
	showError("");
}

function renderActHistory() {
	const list = document.getElementById("actHistoryList");
	if (!list) return;
	list.innerHTML = "";

	const history = readActHistory();
	if (history.length === 0) {
		const empty = document.createElement("div");
		empty.className = "empty-history";
		empty.textContent = "История пуста";
		list.appendChild(empty);
		return;
	}

	history.forEach(function (entry, index) {
		const items = Array.isArray(entry.items) ? entry.items : [];
		const totalKop =
			typeof entry.totalKop === "number"
				? entry.totalKop
				: items.reduce(function (sum, item) {
						return sum + item.qty * item.priceKop;
					}, 0);

		const row = document.createElement("div");
		row.className = "history-item";

		const dateDiv = document.createElement("div");
		dateDiv.className = "history-date";
		dateDiv.textContent =
			`${entry.date || ""} • ${items.length} поз. • ` +
			`${formatMoney(totalKop)} руб.`;

		const textDiv = document.createElement("div");
		textDiv.className = "history-text";
		textDiv.textContent = items
			.map(function (item) {
				return item.qty > 1 ? `${item.name} ×${item.qty}` : item.name;
			})
			.join(", ");

		row.appendChild(dateDiv);
		row.appendChild(textDiv);
		row.addEventListener("click", function () {
			loadActHistoryEntry(index);
		});
		list.appendChild(row);
	});
}

function openActHistoryModal() {
	renderActHistory();
	document.getElementById("actHistoryModal").classList.add("active");
}

function closeActHistoryModal() {
	document.getElementById("actHistoryModal").classList.remove("active");
}

function clearActHistory() {
	if (confirm("Вы уверены, что хотите очистить историю актов?")) {
		localStorage.removeItem(HISTORY_KEY);
		renderActHistory();
	}
}

function pad2(n) {
	return String(n).padStart(2, "0");
}

function formatNow() {
	const d = new Date();
	return (
		`${pad2(d.getDate())}.${pad2(d.getMonth() + 1)}.${d.getFullYear()} ` +
		`${pad2(d.getHours())}:${pad2(d.getMinutes())}`
	);
}

function formatMoney(kop) {
	const rub = Math.floor(kop / 100);
	const frac = kop % 100;
	const rubStr = String(rub).replace(/\B(?=(\d{3})+(?!\d))/g, " ");
	if (frac) {
		return `${rubStr}.${pad2(frac)}`;
	}
	return rubStr;
}

function parseQty(raw) {
	const text = raw.trim();
	if (!/^\d+$/.test(text)) return null;
	const qty = parseInt(text, 10);
	if (qty < 1 || qty > MAX_QTY) return null;
	return qty;
}

function parsePriceKop(raw) {
	let text = raw.trim().replace(/\s+/g, "");
	text = text.replace(/руб\.?$/i, "").replace(/₽$/, "");
	text = text.replace(",", ".");
	if (!/^\d{1,9}(\.\d{1,2})?$/.test(text)) return null;
	const parts = text.split(".");
	const rub = parseInt(parts[0], 10);
	let frac = 0;
	if (parts.length === 2) {
		frac = parseInt(parts[1].padEnd(2, "0"), 10);
	}
	return rub * 100 + frac;
}

function showError(message) {
	document.getElementById("error-message").textContent = message;
}

async function loadActFromUrl() {
	const param = new URLSearchParams(window.location.search).get("act");
	if (!param) return;
	try {
		let b64 = param.replace(/-/g, "+").replace(/_/g, "/");
		while (b64.length % 4) b64 += "=";
		const bin = atob(b64);
		const bytes = Uint8Array.from(bin, function (c) {
			return c.charCodeAt(0);
		});
		if (typeof DecompressionStream === "undefined") {
			throw new Error("DecompressionStream не поддерживается");
		}
		const stream = new Blob([bytes])
			.stream()
			.pipeThrough(new DecompressionStream("deflate"));
		const jsonBytes = new Uint8Array(
			await new Response(stream).arrayBuffer(),
		);
		const data = JSON.parse(new TextDecoder().decode(jsonBytes));
		const rawItems = Array.isArray(data.i) ? data.i : [];
		actItems = [];
		rawItems.forEach(function (raw) {
			if (!Array.isArray(raw) || raw.length < 3) return;
			const name = String(raw[0] || "").trim();
			const qty = parseInt(raw[1], 10);
			const priceKop = parseInt(raw[2], 10);
			if (!name || !(qty >= 1)) return;
			if (!(priceKop >= 0)) return;
			actItems.push({ name: name, qty: qty, priceKop: priceKop });
		});
		const header = document.querySelector(".header");
		if (header) {
			header.textContent = "🧾 Редактирование акта";
		}
	} catch (e) {
		console.error("Ошибка загрузки акта из ссылки:", e);
		showError("Не удалось загрузить акт для редактирования.");
	}
}

function renderItems() {
	const list = document.getElementById("actItems");
	list.innerHTML = "";

	if (actItems.length === 0) {
		const empty = document.createElement("div");
		empty.className = "act-empty";
		empty.textContent = "Позиций пока нет";
		list.appendChild(empty);
	}

	actItems.forEach(function (item, index) {
		const row = document.createElement("div");
		row.className = "act-item";

		const info = document.createElement("div");
		info.className = "act-item-info";

		const name = document.createElement("div");
		name.className = "act-item-name";
		name.textContent = item.name;

		const calc = document.createElement("div");
		calc.className = "act-item-calc";
		calc.textContent =
			`${item.qty} × ${formatMoney(item.priceKop)} = ` +
			`${formatMoney(item.qty * item.priceKop)} руб.`;

		info.appendChild(name);
		info.appendChild(calc);

		const removeBtn = document.createElement("button");
		removeBtn.type = "button";
		removeBtn.className = "act-item-remove";
		removeBtn.setAttribute("aria-label", "Удалить позицию");
		removeBtn.textContent = "✕";
		removeBtn.addEventListener("click", function () {
			actItems.splice(index, 1);
			renderItems();
		});

		row.appendChild(info);
		row.appendChild(removeBtn);
		list.appendChild(row);
	});

	const totalKop = actItems.reduce(function (sum, item) {
		return sum + item.qty * item.priceKop;
	}, 0);
	document.getElementById("actTotal").textContent =
		`${formatMoney(totalKop)} руб.`;
}

function addItem() {
	showError("");
	const nameInput = document.getElementById("itemName");
	const qtyInput = document.getElementById("itemQty");
	const priceInput = document.getElementById("itemPrice");

	const name = nameInput.value.trim().replace(/\s+/g, " ");
	const qty = parseQty(qtyInput.value);
	const priceKop = parsePriceKop(priceInput.value);

	if (!name) {
		showError("Введите название позиции.");
		nameInput.focus();
		return;
	}
	if (name.length > MAX_NAME_LEN) {
		showError(`Название длиннее ${MAX_NAME_LEN} символов.`);
		nameInput.focus();
		return;
	}
	if (name.includes("|")) {
		showError("Название не должно содержать символ «|».");
		nameInput.focus();
		return;
	}
	if (qty === null) {
		showError(`Количество должно быть целым числом от 1 до ${MAX_QTY}.`);
		qtyInput.focus();
		return;
	}
	if (priceKop === null) {
		showError("Укажите цену в рублях, например 1250 или 1250.50.");
		priceInput.focus();
		return;
	}
	if (actItems.length >= MAX_ITEMS) {
		showError(`Максимум ${MAX_ITEMS} позиций.`);
		return;
	}

	actItems.push({ name: name, qty: qty, priceKop: priceKop });
	renderItems();

	nameInput.value = "";
	qtyInput.value = "1";
	priceInput.value = "";
	nameInput.focus();
}

function sendAct() {
	showError("");
	if (actItems.length === 0) {
		showError("Добавьте хотя бы одну позицию.");
		document.getElementById("itemName").focus();
		return;
	}
	if (typeof Telegram === "undefined" || !Telegram.WebApp) {
		showError("Веб-приложение Telegram недоступно.");
		return;
	}

	const data = {
		app_origin: "act",
		date: formatNow(),
		items: actItems.map(function (item) {
			return {
				name: item.name,
				qty: item.qty,
				price_kop: item.priceKop,
			};
		}),
	};

	saveActToHistory();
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
			showError("Не удается вернуться назад.");
		}
	}
}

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
			statusElement.setAttribute("aria-label", "Статус бота: В сети");
		} else {
			statusElement.classList.add("offline");
			statusElement.setAttribute("title", "Бот не в сети");
			statusElement.setAttribute("aria-label", "Статус бота: Не в сети");
		}
	} catch (error) {
		console.error("Ошибка при проверке статуса бота:", error);
		statusElement.classList.remove("online", "offline");
		statusElement.setAttribute("title", "Ошибка проверки статуса");
		statusElement.setAttribute(
			"aria-label",
			"Статус бота: Ошибка проверки",
		);
	}
}

document.addEventListener("DOMContentLoaded", async function () {
	document.getElementById("actDate").textContent =
		`Дата: ${formatNow()} (подставится при отправке)`;

	const cancelBtn = document.querySelector(".cancel-btn");
	if (cancelBtn) {
		cancelBtn.addEventListener("click", goBack);
	}

	const sendBtn = document.querySelector(".send-btn");
	if (sendBtn) {
		sendBtn.addEventListener("click", sendAct);
	}

	document
		.getElementById("addItemBtn")
		.addEventListener("click", addItem);

	const nameInput = document.getElementById("itemName");
	const qtyInput = document.getElementById("itemQty");
	const priceInput = document.getElementById("itemPrice");

	nameInput.addEventListener("keydown", function (event) {
		if (event.key === "Enter") {
			event.preventDefault();
			qtyInput.focus();
			qtyInput.select();
		}
	});
	qtyInput.addEventListener("keydown", function (event) {
		if (event.key === "Enter") {
			event.preventDefault();
			priceInput.focus();
		}
	});
	priceInput.addEventListener("keydown", function (event) {
		if (event.key === "Enter") {
			event.preventDefault();
			addItem();
		}
	});

	await loadActFromUrl();

	const openHistoryBtn = document.getElementById("openActHistoryBtn");
	if (openHistoryBtn) {
		openHistoryBtn.addEventListener("click", openActHistoryModal);
	}
	const closeHistoryBtn = document.getElementById(
		"closeActHistoryBtn",
	);
	if (closeHistoryBtn) {
		closeHistoryBtn.addEventListener("click", closeActHistoryModal);
	}
	const historyModal = document.getElementById("actHistoryModal");
	if (historyModal) {
		historyModal.addEventListener("click", function (event) {
			if (event.target === historyModal) {
				closeActHistoryModal();
			}
		});
	}
	const clearHistoryBtn = document.getElementById(
		"clearActHistoryBtn",
	);
	if (clearHistoryBtn) {
		clearHistoryBtn.addEventListener("click", clearActHistory);
	}

	renderItems();
	checkBotStatus();
	setInterval(checkBotStatus, 30000);
});
