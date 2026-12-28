// Cloudflare Worker: heartbeat/status бота + база актов выполненных работ (D1).
//
// Привязки (Settings → Bindings):
//   KV  STATUS      — bot_last_seen (heartbeat)
//   D1  ACTS_DB     — база актов, схема в schema.sql
// Секретов нет: API актов открыт по URL воркера.

const CORS_HEADERS = {
	"Access-Control-Allow-Origin": "*",
	"Access-Control-Allow-Methods": "GET, POST, DELETE, OPTIONS",
	"Access-Control-Allow-Headers": "Content-Type",
};

const MAX_ITEMS = 64;
const MAX_NAME_LEN = 150;
const MAX_QTY = 9999;
const MAX_PRICE_KOP = 100000000000;
const DATE_RE = /^\d{2}\.\d{2}\.\d{4} \d{2}:\d{2}$/;

function json(data, status = 200) {
	return Response.json(data, { status, headers: CORS_HEADERS });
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

function validateActPayload(data) {
	if (!data || typeof data !== "object") {
		return { error: "Некорректный акт." };
	}
	const rawItems = data.items;
	if (!Array.isArray(rawItems) || rawItems.length === 0) {
		return { error: "Добавьте хотя бы одну позицию." };
	}
	if (rawItems.length > MAX_ITEMS) {
		return { error: `Слишком много позиций (максимум ${MAX_ITEMS}).` };
	}

	const items = [];
	let totalKop = 0;
	for (const raw of rawItems) {
		if (!raw || typeof raw !== "object") {
			return { error: "Некорректная позиция." };
		}
		const name = String(raw.name ?? "")
			.split(/\s+/)
			.filter(Boolean)
			.join(" ");
		if (!name) return { error: "У позиции не указано название." };
		if (name.includes("|")) {
			return { error: "Название позиции не должно содержать «|»." };
		}
		if (name.length > MAX_NAME_LEN) {
			return { error: `Название позиции длиннее ${MAX_NAME_LEN} символов.` };
		}
		const qty = Number(raw.qty ?? 1);
		const priceKop = Number(raw.price_kop ?? -1);
		if (!Number.isInteger(qty) || qty < 1 || qty > MAX_QTY) {
			return { error: `Количество должно быть от 1 до ${MAX_QTY}.` };
		}
		if (
			!Number.isInteger(priceKop) ||
			priceKop < 0 ||
			priceKop > MAX_PRICE_KOP
		) {
			return { error: "Некорректная цена." };
		}
		items.push({ name, qty, price_kop: priceKop });
		totalKop += qty * priceKop;
	}

	let date = String(data.date ?? "").trim();
	if (!DATE_RE.test(date)) date = formatNow();
	const operator = String(data.operator ?? "").trim().slice(0, 100);

	return { items, totalKop, date, operator };
}

function actRowToJson(row) {
	let items = [];
	try {
		const parsed = JSON.parse(row.items);
		if (Array.isArray(parsed)) items = parsed;
	} catch {
		items = [];
	}
	return {
		id: row.id,
		act_date: row.act_date,
		operator: row.operator,
		total_kop: row.total_kop,
		created_at: row.created_at,
		items,
	};
}

async function handleListActs(env, url) {
	const query = (url.searchParams.get("q") || "").trim().toLowerCase();
	const limitRaw = parseInt(url.searchParams.get("limit") || "50", 10);
	const limit = Math.min(100, Math.max(1, Number.isFinite(limitRaw) ? limitRaw : 50));
	const offsetRaw = parseInt(url.searchParams.get("offset") || "0", 10);
	const offset = Math.max(0, Number.isFinite(offsetRaw) ? offsetRaw : 0);

	let result;
	if (query) {
		const like = `%${query}%`;
		result = await env.ACTS_DB.prepare(
			`SELECT id, act_date, operator, items, total_kop, created_at
			 FROM acts
			 WHERE search_text LIKE ? OR LOWER(operator) LIKE ? OR act_date LIKE ?
			 ORDER BY id DESC LIMIT ? OFFSET ?`,
		)
			.bind(like, like, like, limit, offset)
			.all();
	} else {
		result = await env.ACTS_DB.prepare(
			`SELECT id, act_date, operator, items, total_kop, created_at
			 FROM acts
			 ORDER BY id DESC LIMIT ? OFFSET ?`,
		)
			.bind(limit, offset)
			.all();
	}

	const acts = (result.results || []).map(actRowToJson);
	return json({ ok: true, acts });
}

async function handleGetAct(env, id) {
	const row = await env.ACTS_DB.prepare(
		`SELECT id, act_date, operator, items, total_kop, created_at
		 FROM acts WHERE id = ?`,
	)
		.bind(id)
		.first();
	if (!row) return json({ ok: false, error: "Акт не найден." }, 404);
	return json({ ok: true, act: actRowToJson(row) });
}

async function handleCreateAct(request, env) {
	let data;
	try {
		data = await request.json();
	} catch {
		return json({ ok: false, error: "Некорректный JSON." }, 400);
	}
	const parsed = validateActPayload(data);
	if (parsed.error) return json({ ok: false, error: parsed.error }, 400);

	const itemsJson = JSON.stringify(parsed.items);
	const searchText = parsed.items
		.map((item) => item.name.toLowerCase())
		.join(" ");

	const result = await env.ACTS_DB.prepare(
		`INSERT INTO acts (act_date, operator, items, total_kop, search_text)
		 VALUES (?, ?, ?, ?, ?)`,
	)
		.bind(
			parsed.date,
			parsed.operator,
			itemsJson,
			parsed.totalKop,
			searchText,
		)
		.run();

	return json({ ok: true, id: result.meta ? result.meta.last_row_id : null });
}

async function handleDeleteAct(env, id) {
	await env.ACTS_DB.prepare("DELETE FROM acts WHERE id = ?").bind(id).run();
	return json({ ok: true });
}

export default {
	async fetch(request, env) {
		const url = new URL(request.url);

		if (request.method === "OPTIONS") {
			return new Response(null, { headers: CORS_HEADERS });
		}

		// Бот сообщает: "я жив"
		if (request.method === "POST" && url.pathname === "/heartbeat") {
			await env.STATUS.put("bot_last_seen", Date.now().toString());
			return new Response("OK", { headers: CORS_HEADERS });
		}

		// Web App спрашивает: "бот жив?"
		if (request.method === "GET" && url.pathname === "/status") {
			const lastSeen = await env.STATUS.get("bot_last_seen");
			if (!lastSeen) {
				return json({ online: false, last_seen: null });
			}
			const age = Date.now() - Number(lastSeen);
			return json({
				online: age < 2 * 60 * 1000,
				last_seen: Number(lastSeen),
				age_seconds: Math.floor(age / 1000),
			});
		}

		// Акты выполненных работ
		if (url.pathname === "/acts") {
			if (request.method === "GET") return handleListActs(env, url);
			if (request.method === "POST") return handleCreateAct(request, env);
		}
		const actMatch = url.pathname.match(/^\/acts\/(\d+)$/);
		if (actMatch) {
			const id = Number(actMatch[1]);
			if (request.method === "GET") return handleGetAct(env, id);
			if (request.method === "DELETE") return handleDeleteAct(env, id);
		}

		return json({ ok: false, error: "Not found" }, 404);
	},
};
