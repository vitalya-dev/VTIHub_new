-- Схема D1 для базы актов выполненных работ.
-- Выполнить один раз в dash.cloudflare.com → Storage & Databases → D1 → vtihub-acts → Console.

CREATE TABLE IF NOT EXISTS acts (
	id INTEGER PRIMARY KEY AUTOINCREMENT,
	created_at TEXT NOT NULL DEFAULT (datetime('now')),
	act_date TEXT NOT NULL,
	operator TEXT NOT NULL DEFAULT '',
	items TEXT NOT NULL,
	total_kop INTEGER NOT NULL,
	search_text TEXT NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS idx_acts_created ON acts (id DESC);
