# Building Synca

Put the project in a folder with `src/`, `resources/` (the images) and `mod.json`, then run `geode build` in that
folder (the Geode SDK must be set up: `GEODE_SDK`). The `.geode` file ends up in the build folder and, if you have a
Geode profile, in the game's mods folder.

For Android, run `geode build -p android64` (Android NDK r29 or newer, `ANDROID_NDK_ROOT` set). The Windows and Android
builds can be merged into one package that works on both, see below.

## One package for PC and phone
`geode package merge dd3v.synca.geode dd3v.synca.android64.geode` merges the builds into a single `.geode`
(the first file is the base, the others add their platform binaries). The result installs on Windows and on Android.

## Publishing on GitHub (optional)
1. Put the project on GitHub. The workflow in `.github/workflows/build.yml` builds the mod for Windows and Android on
   every push, merges the two into one `.geode` and keeps it under Actions > Build output.
2. To make a release: set `"version"` in `mod.json` (for example `v1.3.1`), then push a tag with the same name:
   `git tag v1.3.1` and `git push origin v1.3.1`. Attach the merged `.geode` to a GitHub release.
