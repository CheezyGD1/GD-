# iOS Build and Compatibility Notes

GD+ targets Geometry Dash 2.2091 with Geode on iOS. An iOS artifact must be built with an iOS-capable Geode SDK/toolchain and tested on the matching game/loader combination.

## Do not assume compatibility
The current repository bootstrap has a CMake entry point and a Geode manifest, but it has not yet been built. The manifest currently declares Geode 4.0.0; this value must be checked against the exact Geode loader installed alongside Geometry Dash 2.2091 before release. The current upstream Geode SDK version is not proof that an older installed loader is compatible.

## Required validation
1. Confirm the exact installed Geode loader version on the target iPhone.
2. Select the matching Geode SDK tag/release and template.
3. Confirm the official iOS build target and required Apple toolchain/signing requirements.
4. Build for iOS (not Win64 or Android).
5. Install on a test device and verify menu/editor hooks, touch interaction, persistence, and crash logs.
6. Test network-disabled behavior and permission-denied states.
7. Publish an artifact only after a successful iOS build and device test.

## Current status
- Bootstrap scaffold exists on `dev/bootstrap`.
- No successful build has been recorded.
- No iOS `.geode` artifact exists yet.
- No online service is deployed.
