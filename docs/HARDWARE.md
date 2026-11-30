# Hardware release gates

The working prototype is an opt-in matched Hub application/Touch application pair with a private Spotify router on the Hub. It uses the existing Hub and handset pairing. It is not a full firmware image and does not replace Home Assistant device integration.

Do not install a development build on a daily-use remote. A supported installer must verify the precise HarmonyNG baseline and hardware model, keep verified backups of the active Hub and handset applications and boot settings, keep device/HA settings untouched, and make a recoverable rollback available before enabling Spotify. Rollback should restore only the matched applications and startup entries changed by this add-on, and confirm the originals are running. It should not reset, adopt, or re-pair a remote.

Before release, validate on a clean supported pair: install without existing Spotify state; complete per-user OAuth authorization; confirm controls and album art across track changes; restart and cold-boot; confirm original device controls, then test exact rollback. Do not distribute personal backups or test with real secrets committed in the repository. No supported unattended installation or general compatibility is claimed.

## Offline installer candidate

The scripts in `installer/` are a bench implementation, not a physical-device
installer. `package.py` assembles and hashes the application pair, router, and
startup helper without including machine configuration. `install.py` runs
against two explicitly tagged disposable Linux directory trees only. It checks
the exact pinned application and boot-script hashes, requires a reviewed boot
anchor and an existing slot, and writes a verified rollback journal before it
replaces any files. An existing Home Assistant peer is read but never edited.
The rollback refuses to overwrite unrelated changes and restores the exact
preinstall file bytes and permissions.

Run `python3 installer/test_install.py -v` to exercise clean install and
rollback, partial install recovery, mismatched or corrupt inputs, existing HA
configuration, and rollback safeguards. The tests use synthetic credentials and
mock files; they do not prove the boot hook, HTTPS runtime, Spotify OAuth, or
live recovery on the Hub and Touch. The package also does not include the
Hub-native HTTPS helper, its library, or Spotify credentials.
