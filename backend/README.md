# GD+ Race backend

Separate service and database for the GD+ mod. This does not connect to or modify CheezyT.

## Current API

- `GET /healthz` — health check
- `POST /v1/session` — create/update a local GD+ player session; send `{ "playerId": "<persistent UUID>", "displayName": "Player" }`
- `POST /v1/races` — create a lobby
- `GET /v1/races/open` — list waiting rooms
- `POST /v1/races/quick-match` — join a waiting room or create one
- `POST /v1/races/:id/join` — join a room
- `PATCH /v1/races/:id/level` — host chooses the level
- `POST /v1/races/:id/start` — host starts when 2+ players are present
- `POST /v1/races/:id/progress` — publish current-attempt progress and optional retry
- `POST /v1/races/:id/finish` — record first finisher as winner
- `GET /v1/races/:id` — room snapshot
- WebSocket: `/ ?raceId=<id>&token=<JWT>` — room updates

Set `DATABASE_URL` and a long random `JWT_SECRET` in the hosting provider. The mod must retain a player UUID and send it to `/v1/session` on startup. This is an early guest-session identity model, not secure Geometry Dash account linking; friend-aware matchmaking will require account linking and a friends endpoint.

## Local setup

Run `npm install`, apply `schema.sql` to the GDPlus-Race database, set environment variables, then `npm start`.
