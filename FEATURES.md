# GD+ Feature Roadmap

GD+ is an original Geometry Dash social, creator, and multiplayer expansion. The yellow-and-black cube-plus identity is retained. Checkboxes track implementation, not promises of availability.

## Status key
- [x] Implemented in the client
- [ ] Not implemented or not yet tested

## GD+ Hub and social foundation
- [x] Separate GD+ and Race entry buttons on the Geometry Dash main menu.
- [ ] Full GD+ Hub navigation for Friends, Parties, Watch, Race, Creator, and Notifications.
- [ ] Friend list with online/offline/playing presence, requests, join-friend actions, and privacy controls.
- [ ] Party creation, private/public invite links, invite notifications, member roles, kick/leave controls.
- [ ] Group chats independent of parties.
- [ ] Activity feed for friend activity and creator uploads.
- [ ] Profile customization: banners, themes, badges, status message, creator showcase.
- [ ] Custom presence statuses (Building, Racing, Recording, etc.).
- [ ] Private friend notes and labels.
- [ ] Central notification inbox with read/unread state and notification preferences.

## Race and competition
- [x] Dedicated Race entry point on the main menu.
- [x] Initial Race screen explaining the planned race destinations and current online-service limitation.
- [ ] Race screen with in-page tabs for Quick Match, Create Room, Friends, Leaderboards, and History.
- [ ] Public/private race rooms and matchmaking.
- [ ] Friend challenges and party-to-race flow.
- [ ] Live race progress, countdown, results, and reconnect handling.
- [ ] Race spectator mode.
- [ ] Custom race rules: attempts, checkpoints, level/difficulty constraints.
- [ ] Team races.
- [ ] Race seasons, leaderboards, and season rewards.
- [ ] Personal race records and history.
- [ ] Race replay playback and shareable results.
- [ ] Tournaments and scheduled community events.

## Parties, voice, and live presence
- [ ] Mobile party voice chat with explicit microphone permission, mute/unmute, per-member mute, output selection, and independent voice leave.
- [ ] Party text chat and member activity.
- [ ] GD Live: party members can broadcast gameplay to invited viewers.
- [ ] Live chat, viewer count, stream permissions, moderation, and report/block controls.
- [ ] Live notifications for followed creators.
- [ ] Watch Parties with synchronized playback and party chat.
- [ ] Live polls and viewer reactions.

## Watch and creator media
- [ ] Watch tab with searchable Geometry Dash gameplay videos.
- [ ] Upload, browse, search, categories, trending/recommended feeds.
- [ ] Likes, comments, shares, creator follows/subscriptions.
- [ ] Short gameplay clips.
- [ ] Video playlists, watch-later list, and creator pages.
- [ ] Creator live directory and live notifications.
- [ ] Creator studio for uploads, drafts, analytics, and moderation.
- [ ] Video upload limits, storage quotas, transcoding, and content reporting.

## Level editor and creator tools
- [ ] Editor Collab entry button and real-time multi-editor sessions.
- [ ] Live collaborator cursors, selection/object synchronization, and presence colors.
- [ ] Owner/editor/viewer roles, invite permissions, and session moderation.
- [ ] Collaborative change history, per-user undo boundaries, autosave, version history, and restore.
- [ ] In-editor chat and optional party voice.
- [ ] Deco Templates editor UI: select the player's own decorated objects/structures and save them as named templates with thumbnail.
- [ ] Personal Deco Template library with categories, favorites, search, preview, and reuse in another level.
- [ ] Template placement/customization with undo support.
- [ ] Community template sharing, discovery, downloads, and report controls.
- [ ] Deco Template Packs: bundle, publish, download, and import/export template collections.
- [ ] Object Presets for reusable colors, groups, and object settings.
- [ ] Level bookmarks and custom collections.
- [ ] Public level collections and sharing.
- [ ] Editor snapshots/checkpoints.
- [ ] Level feedback and friend suggestions.
- [ ] Creator pages showcasing levels, videos, templates, and achievements.

## Progression and community
- [ ] Daily GD+ challenges.
- [ ] Achievement and badge system for racing, creating, and watching.
- [ ] GD+ Marketplace for community templates and profile cosmetics.
- [ ] Community spaces/servers and moderated discovery.
- [ ] Profile verification criteria and anti-impersonation safeguards.

## Platform requirements
- [ ] iOS-first touch layouts, safe-area handling, accessible hit targets, and low-memory behavior.
- [ ] Explicit opt-in for microphone/camera access; clear recording/live indicators.
- [ ] Block, mute, report, rate-limit, and privacy controls throughout social surfaces.
- [ ] Backend authentication, persistence, realtime events, media storage, and moderation.
- [ ] Offline-safe local features and graceful unavailable-service states.
- [ ] Automated builds and device testing for the exact Geometry Dash 2.2091 + Geode loader combination.

## Implementation order
1. Verify the exact Geode SDK/loader version and iOS build toolchain for GD 2.2091.
2. Build a stable GD+ Hub shell and local profile/settings/notification UI.
3. Finish and test local Deco Templates (selection capture, metadata, thumbnail, library, reuse, undo).
4. Build Race UI and authenticated realtime race-room services.
5. Add profiles, friends, parties, notifications, and chat.
6. Add Watch uploads and video delivery, then GD Live and Watch Parties.
7. Add Editor Collab with conflict-safe operation synchronization and recovery.
8. Add progression, marketplace, community moderation, and creator analytics.

## Engineering constraints
- Do not claim a feature is live until its client, backend (where required), permissions, failure states, and tests are implemented.
- Never store OAuth tokens, passwords, or private credentials in the repository.
- Keep all network features behind a versioned service interface so local editor features work without an account.
- For collaborative editing, use ordered operations and server-authoritative revision numbers; avoid treating whole-level snapshots as conflict-free merges.
