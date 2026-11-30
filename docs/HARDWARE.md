# Hardware release gates

The working prototype is an opt-in matched Hub application/Touch application pair with a private Spotify router on the Hub. It uses the existing Hub and handset pairing. It is not a full firmware image and does not replace Home Assistant device integration.

Do not install a development build on a daily-use remote. A supported installer must verify the precise HarmonyNG baseline and hardware model, keep verified backups of the active Hub and handset applications and boot settings, keep device/HA settings untouched, and make a recoverable rollback available before enabling Spotify. Rollback should restore only the matched applications and startup entries changed by this add-on, and confirm the originals are running. It should not reset, adopt, or re-pair a remote.

Before release, validate on a clean supported pair: install without existing Spotify state; complete per-user OAuth authorization; confirm controls and album art across track changes; restart and cold-boot; confirm original device controls, then test exact rollback. Do not distribute personal backups or test with real secrets committed in the repository. No supported unattended installation or general compatibility is claimed.
