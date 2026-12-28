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
// null — локальная история из localStorage; массив — акты из общей базы (D1).
let remoteHistory = null;
let historySearchQuery = "";
let historySearchTimer = null;

async function fetchRemoteActs(query) {
	let url = `${WORKER_URL}/acts?limit=50`;
	if (query) url += `&q=${encodeURIComponent(query)}`;
	const response = await fetch(url);
	if (!response.ok) throw new Error(`HTTP ${response.status}`);
	const data = await response.json();
	if (!data || !Array.isArray(data.acts)) throw new Error("некорректный ответ");
	return data.acts;
}

async function deleteRemoteAct(id) {
	if (!confirm("Удалить акт из общей базы?")) return;
	try {
		const response = await fetch(`${WORKER_URL}/acts/${id}`, {
			method: "DELETE",
		});
		if (!response.ok) throw new Error(`HTTP ${response.status}`);
		showError("");
	} catch (e) {
		console.error("Не удалось удалить акт из базы:", e);
		showError("Не удалось удалить акт из базы.");
		return;
	}
	await refreshActHistory();
}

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

function normalizeActItems(items) {
	return (Array.isArray(items) ? items : [])
		.filter(function (item) {
			if (!item || !item.name) return false;
			const qty = parseInt(item.qty, 10);
			const rawPrice =
				item.priceKop !== undefined ? item.priceKop : item.price_kop;
			const priceKop = parseInt(rawPrice, 10);
			return qty >= 1 && priceKop >= 0;
		})
		.map(function (item) {
			const rawPrice =
				item.priceKop !== undefined ? item.priceKop : item.price_kop;
			return {
				name: String(item.name),
				qty: parseInt(item.qty, 10),
				priceKop: parseInt(rawPrice, 10),
			};
		})
		.slice(0, MAX_ITEMS);
}

function createActFromEntry(entry) {
	if (!entry) return;
	const items = normalizeActItems(entry.items);
	if (items.length === 0) {
		showError("В записи нет корректных позиций.");
		return;
	}
	actItems = items;
	renderItems();
	closeActHistoryModal();
	showError("");
}

function deleteLocalHistoryEntry(index) {
	if (!confirm("Удалить акт из локальной истории?")) return;
	const history = readActHistory();
	history.splice(index, 1);
	writeActHistory(history);
	renderActHistory();
}

async function refreshActHistory() {
	const list = document.getElementById("actHistoryList");
	if (list) {
		list.innerHTML = "";
		const loading = document.createElement("div");
		loading.className = "empty-history";
		loading.textContent = "Загрузка...";
		list.appendChild(loading);
	}
	try {
		remoteHistory = await fetchRemoteActs(historySearchQuery);
	} catch (e) {
		console.warn("База актов недоступна, показываю локальную историю:", e);
		remoteHistory = null;
	}
	renderActHistory();
}

function renderActHistory() {
	const list = document.getElementById("actHistoryList");
	if (!list) return;
	list.innerHTML = "";

	const query = historySearchQuery.trim().toLowerCase();
	let entries;

	if (remoteHistory !== null) {
		entries = remoteHistory.map(function (act) {
			const items = normalizeActItems(act.items);
			return {
				id: act.id,
				date: act.act_date || "",
				operator: act.operator || "",
				items: items,
				totalKop:
					typeof act.total_kop === "number"
						? act.total_kop
						: items.reduce(function (sum, item) {
								return sum + item.qty * item.priceKop;
							}, 0),
				remote: true,
			};
		});
	} else {
		entries = readActHistory().map(function (entry, index) {
			const items = normalizeActItems(entry.items);
			const totalKop =
				typeof entry.totalKop === "number"
					? entry.totalKop
					: items.reduce(function (sum, item) {
							return sum + item.qty * item.priceKop;
						}, 0);
			return {
				id: index,
				date: entry.date || "",
				operator: "",
				items: items,
				totalKop: totalKop,
				remote: false,
			};
		});
		if (query) {
			entries = entries.filter(function (entry) {
				if (entry.date.toLowerCase().includes(query)) return true;
				return entry.items.some(function (item) {
					return item.name.toLowerCase().includes(query);
				});
			});
		}
	}

	const clearBtn = document.getElementById("clearActHistoryBtn");
	if (clearBtn) {
		clearBtn.style.display = remoteHistory !== null ? "none" : "";
	}

	if (entries.length === 0) {
		const empty = document.createElement("div");
		empty.className = "empty-history";
		empty.textContent = query ? "Ничего не найдено" : "История пуста";
		list.appendChild(empty);
		return;
	}

	entries.forEach(function (entry) {
		const row = document.createElement("div");
		row.className = "history-item";

		const dateDiv = document.createElement("div");
		dateDiv.className = "history-date";
		const operatorPrefix = entry.operator ? `${entry.operator} • ` : "";
		dateDiv.textContent =
			`${operatorPrefix}${entry.date} • ${entry.items.length} поз. • ` +
			`${formatMoney(entry.totalKop)} руб.`;

		const textDiv = document.createElement("div");
		textDiv.className = "history-text";
		textDiv.textContent = entry.items
			.map(function (item) {
				return item.qty > 1 ? `${item.name} ×${item.qty}` : item.name;
			})
			.join(", ");

		const actions = document.createElement("div");
		actions.className = "history-actions";

		const createBtn = document.createElement("button");
		createBtn.type = "button";
		createBtn.className = "history-action-btn";
		createBtn.textContent = "🆕 Создать на основе";
		createBtn.addEventListener("click", function (event) {
			event.stopPropagation();
			createActFromEntry(entry);
		});

		const deleteBtn = document.createElement("button");
		deleteBtn.type = "button";
		deleteBtn.className = "history-action-btn history-delete-btn";
		deleteBtn.setAttribute("aria-label", "Удалить акт");
		deleteBtn.textContent = "🗑";
		deleteBtn.addEventListener("click", function (event) {
			event.stopPropagation();
			if (entry.remote) {
				deleteRemoteAct(entry.id);
			} else {
				deleteLocalHistoryEntry(entry.id);
			}
		});

		actions.appendChild(createBtn);
		actions.appendChild(deleteBtn);
		row.appendChild(dateDiv);
		row.appendChild(textDiv);
		row.appendChild(actions);
		list.appendChild(row);
	});
}

function openActHistoryModal() {
	document.getElementById("actHistoryModal").classList.add("active");
	refreshActHistory();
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

let dragState = null;

function startItemDrag(event, handle, row) {
	if (event.pointerType === "mouse" && event.button !== 0) return;
	const list = document.getElementById("actItems");
	event.preventDefault();
	dragState = {
		pointerId: event.pointerId,
		handle: handle,
		row: row,
		list: list,
	};
	row.classList.add("dragging");
	try {
		handle.setPointerCapture(event.pointerId);
	} catch (e) {
		console.warn("setPointerCapture:", e);
	}
}

function moveItemDrag(event) {
	if (!dragState || event.pointerId !== dragState.pointerId) return;
	event.preventDefault();
	const row = dragState.row;
	const list = dragState.list;
	const el = document.elementFromPoint(event.clientX, event.clientY);
	const target = el && el.closest ? el.closest(".act-item") : null;
	if (target && target !== row && list.contains(target)) {
		const rect = target.getBoundingClientRect();
		const after = event.clientY > rect.top + rect.height / 2;
		list.insertBefore(row, after ? target.nextSibling : target);
	}
	const margin = 70;
	if (event.clientY < margin) {
		window.scrollBy(0, -12);
	} else if (event.clientY > window.innerHeight - margin) {
		window.scrollBy(0, 12);
	}
}

function endItemDrag(event) {
	if (!dragState || event.pointerId !== dragState.pointerId) return;
	const state = dragState;
	dragState = null;
	state.row.classList.remove("dragging");
	try {
		state.handle.releasePointerCapture(event.pointerId);
	} catch (e) {
		// указатель уже отпущен
	}
	const order = Array.from(state.list.querySelectorAll(".act-item"))
		.map(function (el) {
			return el._actItem;
		})
		.filter(Boolean);
	if (order.length === actItems.length) actItems = order;
	renderItems();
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
		row._actItem = item;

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

		const actions = document.createElement("div");
		actions.className = "act-item-actions";

		const dragHandle = document.createElement("button");
		dragHandle.type = "button";
		dragHandle.className = "act-item-drag";
		dragHandle.setAttribute("aria-label", "Перетащить позицию");
		dragHandle.textContent = "☰";
		dragHandle.addEventListener("pointerdown", function (event) {
			startItemDrag(event, dragHandle, row);
		});
		dragHandle.addEventListener("pointermove", moveItemDrag);
		dragHandle.addEventListener("pointerup", endItemDrag);
		dragHandle.addEventListener("pointercancel", endItemDrag);

		const removeBtn = document.createElement("button");
		removeBtn.type = "button";
		removeBtn.className = "act-item-remove";
		removeBtn.setAttribute("aria-label", "Удалить позицию");
		removeBtn.textContent = "✕";
		removeBtn.addEventListener("click", function () {
			actItems.splice(index, 1);
			renderItems();
		});

		actions.appendChild(dragHandle);
		actions.appendChild(removeBtn);
		row.appendChild(info);
		row.appendChild(actions);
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
	try {
		Telegram.WebApp.sendData(JSON.stringify(data));
	} catch (e) {
		console.error("Ошибка отправки акта:", e);
		showError("Не удалось отправить акт. Откройте форму заново из меню бота.");
		return;
	}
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

	const openHistoryBtn = document.getElementById("openActHistoryBtn");
	if (openHistoryBtn) {
		openHistoryBtn.addEventListener("click", openActHistoryModal);
	}
	const historySearchInput = document.getElementById("actHistorySearch");
	if (historySearchInput) {
		historySearchInput.addEventListener("input", function () {
			historySearchQuery = historySearchInput.value;
			clearTimeout(historySearchTimer);
			historySearchTimer = setTimeout(refreshActHistory, 300);
		});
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
