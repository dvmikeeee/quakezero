# IRON VEIL Central Backend (MVP)

Zero-dependency Python 3.10+ central API + SQLite store. No `pip install` needed.

```
python backend/server.py                         # http://127.0.0.1:8787, db backend/data/central.db
python tools/central/agent.py --help             # server-side sidecar
python tools/central/test_central.py -v          # end-to-end tests (starts its own backend)
```

Default dev settings: dev Steam tickets (`ticket: "dev"`), reusable bootstrap code `DEV-BOOTSTRAP`,
admin key `dev-admin-key`, attestation accepts any complete build unless `CENTRAL_ALLOWED_BUILDS` is set.

See [docs/CENTRAL_ARCHITECTURE.md](../docs/CENTRAL_ARCHITECTURE.md) for the API, schema, env vars,
security caveats, ql/qc sidecar integration and cluster/Postgres/Redis deployment notes.
Container example: `backend/Dockerfile`, `backend/docker-compose.yml`.
