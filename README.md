# Spotify for HarmonyNG

An independent prototype that brings Spotify playback controls and now-playing artwork to a Logitech Harmony Touch paired with an existing HarmonyNG Hub. The Hub talks directly to Spotify; a PC and Home Assistant are not needed during playback. This is a remote control, not a Spotify audio player. Existing Home Assistant smart-home controls are separate.

**Status:** source preview, not a drop-in plugin or firmware image. Proven on one existing Harmony Hub + Harmony Touch pair. A clean hardware install, cold-boot behavior, additional remote models, and compatibility with newer HarmonyNG versions are not yet certified. No installer or binaries are supplied here.

- [Build and run the offline tests](docs/BUILD.md)
- [Installation and rollback status](docs/HARDWARE.md)
- [Agent handoff](AGENTS.md)

Each setup uses its own Spotify developer app/account. See [Spotify's development-mode limits](https://developer.spotify.com/documentation/web-api/concepts/quota-modes). Do not commit Spotify tokens, hub pairing keys, configuration, backups, device identifiers, or logs containing personal information.

Credit: based on [iranl/harmony-ng](https://github.com/iranl/harmony-ng). Upstream notices are in [LICENSE.upstream](LICENSE.upstream); individual vendored headers carry their own terms. Independent project, not affiliated with Logitech, Spotify, or HarmonyNG. Confirm licensing of project-authored code and third-party components before public distribution.
