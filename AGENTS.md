# Agent handoff

This package is an offline development workspace for a **HarmonyNG Spotify remote-control and artwork** prototype. Read README.md and docs/BUILD.md first. No hardware is needed to inspect the code or run tests. Do not treat this repository as authorization to access, modify, reboot, reset, sync, pair, or publish anything.

## Code map

- paired-native/modules/music_hub.c: Hub radio routing and request arbitration.
- paired-native/modules/music_remote.c: Touch screen, button dispatch, artwork display and lifecycle.
- paired-native/modules/music_ha.c: separate Home Assistant device view. Keep existing HA behavior isolated from Spotify.
- paired-native/stage.py: stages modules and adds scoped wiring to one pinned upstream HarmonyNG revision; edits generated source only.
- art-radio/: cover codec and bounded radio transfer sessions. Fixtures are synthetic.
- spotify-radio-candidate/: Spotify API client and private Hub router. The desktop process is not needed during playback.
- recovery-staging/local-spotify-ui/: shared presentation and playback view code; not a recovery deployment bundle.

## Workflow

1. Start from a clean checkout and use the exact upstream revision in docs/BUILD.md. Do not silently run against another revision.
2. Change the tracked modules or staging script, not paired-native/source/. Recreate the staged tree when updating the baseline.
3. Run sh test.sh. Add a regression test for changes to playback controls, invalid input, missing or stale artwork, track changes, radio arbitration, or interruption. The suite uses local mocks; a passing run is not a hardware install test.
4. Report which checks ran and whether they were offline or on physical hardware. Radio transfer time is not the full elapsed time until artwork appears.
5. Leave hardware, user credentials, real network addresses, and GitHub visibility alone unless explicitly authorized. Never copy a paired-device key, OAuth token, hub backup, live config, or install-specific build into the repository. Keep Spotify separate from HA device controls.

## Offline installer candidate

The `installer/` scripts target tagged disposable directory trees only. Run
`python3 installer/test_install.py -v` after touching the bundle manifest,
baseline validation, journal, startup wiring, or rollback. Do not remove the
bench-only guard or treat the fixture tests as authorization to install on a
physical Hub or Touch.
