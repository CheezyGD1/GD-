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

## Friends API

- `GET /v1/players/search?q=<name>` — find players by display name
- `GET /v1/friends` — friend list plus incoming/outgoing requests and online presence
- `POST /v1/friends/requests` — send `{ "playerId": "<UUID>" }`
- `POST /v1/friends/requests/:id/accept` — accept an incoming request
- `POST /v1/friends/requests/:id/decline` — decline an incoming request
- `DELETE /v1/friends/:playerId` — remove a friend

Online presence is based on authenticated API activity in the last 90 seconds. Run the updated `schema.sql` to add the friendship tables.

## Parties, chat, and notifications API

- `POST /v1/parties` — create a party with `{ "name": "..." }`
- `GET /v1/parties/me` — list joined parties
- `POST /v1/parties/:id/invites` — invite a player by `playerId`
- `GET /v1/party-invites` — list incoming invites
- `POST /v1/party-invites/:id/accept` or `/decline`
- `POST /v1/parties/:id/leave` — leave; ownership passes to the earliest remaining member
- `GET /v1/parties/:id/messages` and `POST /v1/parties/:id/messages` — member-only group chat
- `GET /v1/notifications` and `PATCH /v1/notifications/:id/read` — inbox

Apply the additive party and notification tables in `schema.sql` before using these routes.


### Party moderation
- `PATCH /v1/parties/:id/members/:playerId/role` — owner-only; accepts `{"role":"moderator"}` or `{"role":"member"}`.
- `DELETE /v1/parties/:id/members/:playerId` — owner can remove any non-owner; moderators can remove regular members only.
- Ownership is transferred in both the membership row and party record when the owner leaves.


### Race history
- `GET /v1/races/history` — authenticated player's completed race history (latest 25) and aggregate races, wins, finishes, average attempts, and best progress.


### Additional GD+ APIs
- Race invitations: `POST /v1/races/:id/invites`, `GET /v1/race-invites`, and accept/decline endpoints under `/v1/race-invites/:id`.
- Watch: `POST /v1/watch/posts`, `GET /v1/watch/feed`, post like/unlike, comments, save, saved feed, reports, creator profile, and follow/unfollow endpoints.
- Editor collaboration: create/list sessions, friend invites, session details, ordered operation retrieval, optimistic revisioned operation writes, and owner close.
- Live directory: create/list/join/end session metadata. Actual stream transport is not configured.
- Party WebSocket: connect with `?partyId=<id>&token=<jwt>`; party messages are broadcast as `party.message` events. REST polling remains supported.
- Watch accepts externally hosted HTTPS video URLs. Direct binary uploads and transcoding are not configured.


### Private video file uploads
- `POST /v1/watch/upload-url` accepts `contentType` (MP4, WebM, or MOV) and `size` (1–104857600 bytes). It returns a short-lived signed PUT URL, object key, and required headers.
- Upload the binary with the returned method/URL/headers, then create a Watch post with `objectKey` and a title at `POST /v1/watch/posts`.
- Feed and saved-post responses return short-lived signed GET URLs for private Neon Object Storage objects.
- The storage bucket is private. The API signs each upload/download; the native GD+ screen currently posts external HTTPS URLs and does not yet include the iOS binary file picker.


### Player profiles and presence
- `PATCH /v1/me/profile` updates the optional display name, status message, and profile visibility (`public`, `friends`, or `private`).
- `PATCH /v1/me/presence` updates activity (`online`, `building`, `racing`, `recording`, `watching`, or `away`) and optional current level ID.
- `GET /v1/players/:id/profile` enforces profile visibility and returns activity, status, current level ID, and online state.
- Friend list rows now include activity and status message.


### Creator playlists and feed discovery
- `GET /v1/watch/feed?sort=latest|trending|following&q=<search>` — latest, most-liked, followed-creator feed, and title/creator search.
- `POST /v1/watch/playlists`, `GET /v1/watch/playlists/me`, `GET /v1/watch/playlists/:id`, `POST /v1/watch/playlists/:id/posts`, and `DELETE /v1/watch/playlists/:id/posts/:postId`.
- New uploads create inbox notifications for the creator's followers.
