# iOS Build and Compatibility Notes

GD+ targets Geometry Dash 2.2091 and Geode loader 6.1.0 on iOS.

## Build
The GitHub Actions workflow `.github/workflows/build-ios.yml` builds the iOS target with the Geode Docker build action. The workflow then inspects the generated `.geode` archive and fails unless it contains:

- `mod.json` with mod ID `cheezy.gdplus`
- Geode minimum version `6.1.0`
- iOS Geometry Dash version `2.2091`
- `cheezy.gdplus.ios.dylib`
- An ARM64 Mach-O binary marked for iOS, with minimum deployment target iOS 14.0

## Verified build #223
- Commit: `28f02fdfd36b9c32bff92efb52a35974bc8b704e`
- GitHub Actions run: https://github.com/CheezyGD1/GD-Plus/actions/runs/51391736339
- Build result: successful
- Artifact: `geode-build-ios`
- Package contents inspected: `cheezy.gdplus.geode`, `mod.json`, `.geode_cache`, `about.md`, and `cheezy.gdplus.ios.dylib`
- Binary inspection: ARM64 Mach-O, iOS platform, minimum iOS 14.0

## Important limitation
A successful compile and valid-looking package do not prove that the installed launcher accepts or loads the mod on a physical device. Build #223 has not been verified in-game on the target iPhone. If Geode still reports that no binary exists, the next diagnostic must capture the exact imported file and loader-side platform detection; changing the filename or re-signing without evidence is not justified.
