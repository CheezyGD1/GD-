# GD+ Service Architecture (Design Draft)

This document describes the service boundary needed for the accepted feature roadmap. It is not a deployed backend or a claim that endpoints already exist.

## Principles
- Version every route under `/v1`.
- Use short-lived access tokens and refresh-token rotation; never embed secrets in the mod.
- Enforce authorization on the server for party membership, uploads, editor roles, and moderation.
- Use cursor pagination, request IDs, rate limits, and idempotency keys for writes.
- Keep local Deco Templates usable without network access; sync only when the user enables it.
- Realtime transport may use WebSocket; media bytes belong in object storage/CDN, not realtime messages.

## Core resources
- Account/Profile: public profile, cosmetic selections, status, privacy settings.
- Friend: request, accepted relationship, block, presence.
- Notification: typed event, read state, delivery preferences.
- Party: owner, members, role, invite, text messages, voice session metadata.
- Race: room, participants, rules, level reference, progress events, result, replay.
- Media: upload session, asset, transcode state, visibility, report state.
- Creator: follow relationship, playlist, bookmark, collection.
- Template: owner, name, thumbnail, serialized selected-object data, tags, visibility, version.
- TemplatePack: owner, manifest, template versions, import/export package.
- CollaborationSession: level reference, participants, permissions, revision, operation log, snapshots.
- Achievement: definition, user progress, awarded badge.
- MarketplaceListing: asset reference, creator, price/free status, moderation state.

## REST route map (planned)
- `POST /v1/auth/session`, `POST /v1/auth/refresh`, `DELETE /v1/auth/session`
- `GET/PATCH /v1/me`, `GET /v1/profiles/{id}`
- `GET/POST /v1/friends/requests`, `POST /v1/friends/{id}/accept`, `DELETE /v1/friends/{id}`
- `POST /v1/blocks/{id}`, `DELETE /v1/blocks/{id}`
- `GET /v1/notifications`, `POST /v1/notifications/{id}/read`
- `POST /v1/parties`, `POST /v1/parties/{id}/invites`, `POST /v1/parties/{id}/join`, `DELETE /v1/parties/{id}/members/me`
- `POST /v1/races`, `POST /v1/races/{id}/join`, `POST /v1/races/{id}/start`, `GET /v1/races/{id}/results`
- `POST /v1/media/uploads`, `POST /v1/media/uploads/{id}/complete`, `GET /v1/media/{id}`
- `GET/POST /v1/videos`, `POST /v1/videos/{id}/likes`, `POST /v1/videos/{id}/comments`, `POST /v1/creators/{id}/follow`
- `GET/POST /v1/templates`, `GET/PUT/DELETE /v1/templates/{id}`, `POST /v1/template-packs`
- `POST /v1/collab-sessions`, `POST /v1/collab-sessions/{id}/join`, `GET /v1/collab-sessions/{id}/snapshot`
- `POST /v1/reports`, `POST /v1/marketplace/listings`

## Realtime event families (planned)
- Presence: `presence.changed`
- Parties: `party.member_joined`, `party.member_left`, `party.invite_received`, `party.chat_message`
- Voice/live: `voice.session_state`, `live.started`, `live.ended`, `live.viewer_count`
- Race: `race.countdown`, `race.progress`, `race.finished`, `race.cancelled`
- Collaboration: `collab.operation`, `collab.cursor`, `collab.selection`, `collab.revision`, `collab.snapshot_required`
- Media: `media.transcode_state`, `video.published`

## Safety and abuse prevention
- Require opt-in permissions before microphone/camera capture and display persistent live/recording state.
- Provide block/mute/report controls, content moderation queues, upload scanning, and rate limits.
- Never expose private party details, hidden profiles, friend notes, or private editor sessions to unauthorized users.
- Keep voice/video session metadata separate from media content; define retention and deletion policies before launch.
- Validate all uploaded template packages and level data before parsing; impose size and resource limits.
