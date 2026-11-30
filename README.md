# Spotify for HarmonyNG

An independent prototype that brings Spotify playback controls and now-playing artwork to a Logitech Harmony Touch paired with an existing HarmonyNG Hub. The Hub talks directly to Spotify; a PC and Home Assistant are not needed during playback. This is a remote control, not a Spotify audio player. Existing Home Assistant smart-home controls are separate.

**Early test preview.** The prototype worked on one existing HarmonyNG Hub and Harmony Touch pair. Other HarmonyNG versions, remote models, or setups may need changes. The downloadable test ZIP is for **offline testing only**. Do not install it on a physical Hub or Touch: a clean hardware install, Spotify authorization from scratch, cold boot, and rollback have not been verified.

For testers: extract the source ZIP and run `python3 installer/test_install.py -v` from the project directory. It uses disposable folders and needs no Spotify account or Harmony hardware. If you report a problem, include your OS, Python version, and the failing test output. Leave out tokens, pairing keys, and personal configuration.

- [Build and run the offline tests](docs/BUILD.md)
- [Installation and rollback status](docs/HARDWARE.md)
- [Agent handoff](AGENTS.md)

Each setup uses its own Spotify developer app/account. See [Spotify's development-mode limits](https://developer.spotify.com/documentation/web-api/concepts/quota-modes). Do not commit Spotify tokens, hub pairing keys, configuration, backups, device identifiers, or logs containing personal information.

Credit: based on [iranl/harmony-ng](https://github.com/iranl/harmony-ng). Upstream notices are in [LICENSE.upstream](LICENSE.upstream); individual vendored headers carry their own terms. Independent project, not affiliated with Logitech, Spotify, or HarmonyNG. Confirm licensing of project-authored code and third-party components before public distribution.
