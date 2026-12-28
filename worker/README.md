# Cloudflare Worker `vtihub`

Воркер на `https://vtihub.vitalya-dev.workers.dev`: heartbeat/status бота и база актов выполненных работ в D1. Деплоится вручную через дашборд Cloudflare (`dash.cloudflare.com` → Workers & Pages → vtihub → Edit code). Секретов нет — API актов открыт по URL воркера.

## Что нужно один раз настроить в дашборде

1. **Создать БД D1**: Storage & Databases → D1 → Create database, имя `vtihub-acts`.
2. **Выполнить схему**: открыть `vtihub-acts` → Console → вставить содержимое `schema.sql` из этого каталога.
3. **Привязки воркера** (Workers & Pages → vtihub → Settings → Bindings):
   - KV namespace `STATUS` (уже есть, для heartbeat);
   - D1 database `ACTS_DB` → `vtihub-acts`.
4. **Код**: заменить содержимое Edit code на `worker.js` из этого каталога → Deploy.

## API

- `POST /heartbeat`, `GET /status` — как раньше.
- `GET /acts?q=&limit=50&offset=0` — список актов (новые сверху), поиск по названиям позиций/оператору/дате.
- `GET /acts/:id` — один акт.
- `DELETE /acts/:id` — удалить акт.
- `POST /acts` — сохранить акт из бота.
