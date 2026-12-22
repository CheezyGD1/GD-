# GD+

An original Geometry Dash social, creator, and multiplayer expansion by CheezyGD1.

## Project status

GD+ is in early development. The current branch contains a Geode bootstrap scaffold and the complete accepted feature roadmap. The listed social, media, race, voice, live, and collaboration systems are not implemented or deployed yet.

## Accepted feature scope

See [FEATURES.md](FEATURES.md) for the full 30-feature roadmap and implementation order. Major systems include:

- GD+ Hub, friends, parties, notifications, profiles, and activity feed
- Mobile party voice chat and GD Live
- Multiplayer races, seasons, team races, spectators, and replays
- Watch video platform, clips, playlists, and creator pages
- Editor Collab and player-created Deco Templates / Template Packs
- Bookmarks, collections, snapshots, achievements, and marketplace

## Architecture and platform notes

- [Backend architecture draft](docs/BACKEND_ARCHITECTURE.md)
- [iOS build and compatibility notes](docs/IOS_BUILD.md)

## Development branch

Active work is on `dev/bootstrap`; `main` is left untouched while the scaffold is developed.

## Important

No successful build or installable iOS `.geode` artifact has been produced yet. Before release, the Geode SDK/loader version must be matched to Geometry Dash 2.2091, then the iOS target must be built and tested on-device. Online systems also require a deployed backend and media/voice infrastructure.
