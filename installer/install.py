#!/usr/bin/env python3
"""Offline install/rollback transaction for two disposable Harmony filesystem roots."""
import argparse
import hashlib
import ipaddress
import json
import os
import re
import secrets
import stat
import tempfile
from pathlib import Path

VERS = "harmony-ng-spotify-bench-v1"
MAP = {
    "hub:data/harmony/bin/hub_rf": ("hub_rf", 0o755),
    "touch:data/remote_ui": ("remote_ui", 0o755),
    "hub:data/harmony/spotify-direct/spotify-hub-router": ("spotify-hub-router", 0o755),
}
BOOT = "hub:data/harmony/init.sh"
PEER = "hub:data/harmony/spotify_pair.peer"
ROUTER_DIR = "hub:data/harmony/spotify-direct"
MARK = "touch:data/harmony_spotify_pair_enabled"
FAST = "touch:data/harmony_spotify_fast_enabled"
BASES = (next(iter(MAP)), "touch:data/remote_ui", BOOT)
DIGEST = re.compile(r"[0-9a-f]{64}")
BOOT_CMD = b'/data/harmony/spotify-direct/start.sh'
BOOT_TAIL = b'\n# harmony-ng-spotify boot hook\n[ ! -x /data/harmony/spotify-direct/start.sh ] || /data/harmony/spotify-direct/start.sh\n'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def child(root, name):
    out = root
    for part in Path(name).parts:
        if part in ("/", "..", "."):
            raise ValueError("Unsafe path")
        out = out / part
        if out.is_symlink():
            raise ValueError("Symlink refused: " + str(out))
    return out


def atom(path, data, mode=0o600):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temp = tempfile.mkstemp(prefix=".spotify-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            os.fchmod(f.fileno(), mode)
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temp, path)
        syncdir(path.parent)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)


def syncdir(path):
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def regular(path):
    if not path.is_file() or path.is_symlink():
        raise ValueError("Expected regular file: " + str(path))
    return path.read_bytes()


def elf_machine(data):
    if len(data) < 52 or data[:4] != b'\x7fELF' or data[4] != 1 or data[5] not in (1, 2):
        raise ValueError("Expected a 32-bit ELF application")
    return int.from_bytes(data[18:20], "little" if data[5] == 1 else "big")


def restore(resolve, state):
    journal = json.loads(regular(state / "journal.json"))
    if journal["version"] != VERS:
        raise ValueError("Invalid rollback journal version")
    plan = []
    for key, row in journal["files"].items():
        if key not in allowed():
            raise ValueError("Unrecognized path in journal")
        dest = resolve(key)
        original = row["before"]
        data = None
        if original:
            data = regular(child(state, row["backup"]))
            if sha(data) != original:
                raise ValueError("Corrupt backup: " + key)
        seen = sha(regular(dest)) if dest.exists() else None
        mutable = key == ROUTER_DIR + "/refresh" and not original and dest.exists() and stat.S_IMODE(dest.stat().st_mode) == 0o600
        if seen not in (original, row["after"]) and not mutable:
            raise ValueError("Refusing to overwrite a file changed since install: " + key)
        plan.append((dest, seen, original, data, row["mode"]))
    for dst, seen, original, data, mode in reversed(plan):
        if seen == original and (data is None or stat.S_IMODE(dst.stat().st_mode) == mode):
            continue
        if data is None:
            dst.unlink()
            syncdir(dst.parent)
        else:
            atom(dst, data, mode)
    folder = resolve(ROUTER_DIR)
    if folder.is_dir() and not any(folder.iterdir()):
        folder.rmdir()
        syncdir(folder.parent)
    atom(state / "rolled-back", b"ok\n")


def allowed():
    return set(MAP) | {BOOT, PEER, MARK, FAST} | {
        ROUTER_DIR + "/" + f for f in ("start.sh", "hub_fetch", "libbearssl.so.0", "cacert.pem", "client", "refresh", "local.key")
    }


def install(args, resolve, state):
    if state.exists():
        raise ValueError("State directory already exists; do not overwrite a rollback")
    bundle = args.bundle.resolve(strict=True)
    manifest = json.loads(regular(bundle / "manifest.json"))
    if manifest.get("version") != VERS or set(manifest.get("files", ())) != {x[0] for x in MAP.values()} | {"start.sh"}:
        raise ValueError("Invalid bundle manifest")
    baseline = json.loads(regular(args.baseline))
    if set(baseline) != set(BASES) or not all(isinstance(v, str) and DIGEST.fullmatch(v) for v in baseline.values()):
        raise ValueError("Baseline must pin Hub/Touch applications and Hub boot script")
    prior = {}
    for key in BASES:
        prior[key] = regular(resolve(key))
        if sha(prior[key]) != baseline[key]:
            raise ValueError("Baseline mismatch: " + key)
    if BOOT_CMD in prior[BOOT] or not prior[BOOT].startswith(b"#!/bin/sh"):
        raise ValueError("Unsupported startup script")
    # A unique placeholder must be reviewed on the pinned baseline. Never
    # append blindly after a daemon wait or exit statement.
    hook = regular(args.boot_anchor).rstrip(b"\n")
    if not hook or not hook.startswith((b"#", b"wait", b"exit")) or b"\n" in hook or prior[BOOT].splitlines().count(hook) != 1:
        raise ValueError("Expected one exact boot anchor line")
    before_hook, after_hook = prior[BOOT].split(hook, 1) if prior[BOOT].count(hook) == 1 else (None, None)
    if before_hook is None:
        raise ValueError("Ambiguous startup anchor")
    outputs = {BOOT: (before_hook + BOOT_TAIL + hook + after_hook, stat.S_IMODE(resolve(BOOT).stat().st_mode))}
    for key, (name, mode) in MAP.items():
        data = regular(bundle / name)
        if sha(data) != manifest["files"][name] or elf_machine(data) != (40 if key.startswith("touch:") else 8):
            raise ValueError("Invalid application in bundle: " + name)
        outputs[key] = data, mode
    start = regular(bundle / "start.sh")
    if sha(start) != manifest["files"]["start.sh"]:
        raise ValueError("Invalid startup helper")
    inputs = args.runtime.resolve(strict=True)
    for name, mode in (("hub_fetch", 0o700), ("libbearssl.so.0", 0o600), ("cacert.pem", 0o600), ("client", 0o600), ("refresh", 0o600)):
        data = regular(child(inputs, name))
        if len(data) > 2_000_000 or not data:
            raise ValueError("Invalid runtime input: " + name)
        if name in ("hub_fetch", "libbearssl.so.0") and elf_machine(data) != 8:
            raise ValueError("Not a MIPS runtime input: " + name)
        if name == "cacert.pem" and b"-----BEGIN CERTIFICATE-----" not in data:
            raise ValueError("Invalid CA bundle")
        if name == "client" and not re.fullmatch(rb"[0-9a-f]{32}", data.strip()):
            raise ValueError("Invalid Spotify client ID")
        if name == "refresh" and not re.fullmatch(rb"[a-zA-Z0-9._~+/=-]{1,4095}", data.strip()):
            raise ValueError("Invalid Spotify refresh token file")
        outputs[ROUTER_DIR + "/" + name] = data, mode
    # Preserve the original HA peer. Mixed mode must use its existing key;
    # Spotify-only mode creates a fresh installation key.
    existing_ha = resolve("hub:data/harmony/now_playing.peer")
    if existing_ha.exists():
        host, raw_port, raw_key = regular(existing_ha).decode("ascii").split()
        ha = ipaddress.IPv4Address(host)
        if ha.is_loopback or ha.is_unspecified or host == "10.254.253.252" or not 1 <= int(raw_port) <= 65535 or not DIGEST.fullmatch(raw_key):
            raise ValueError("Unsupported existing Home Assistant peer")
        if stat.S_IMODE(existing_ha.stat().st_mode) & 0o077:
            raise ValueError("Existing Home Assistant peer permissions are too broad")
        key = raw_key
    else:
        key = secrets.token_hex(32)
        outputs[ROUTER_DIR + "/local.key"] = (key + "\n").encode(), 0o600
    outputs[ROUTER_DIR + "/start.sh"] = start, 0o700
    outputs[PEER] = f"{args.slot} 10.254.253.252 43872 {key}\n".encode(), 0o600
    outputs[MARK] = b"", 0o600
    outputs[FAST] = b"", 0o600
    if resolve(ROUTER_DIR).exists():
        raise ValueError("Existing Spotify runtime directory; not overwriting")
    for key in outputs.keys() - prior.keys():
        if resolve(key).exists():
            raise ValueError("Unexpected existing Spotify setting: " + key)
    state.mkdir(mode=0o700)
    files = {}
    for n, (key, (data, mode)) in enumerate(outputs.items()):
        old = prior.get(key)
        backup = f"backup-{n}"
        old_mode = stat.S_IMODE(resolve(key).stat().st_mode) if old is not None else None
        if old is not None:
            atom(state / backup, old, 0o600)
            if sha(regular(state / backup)) != baseline[key]:
                raise ValueError("Rollback copy failed verification: " + key)
        files[key] = {"before": sha(old) if old is not None else None, "after": sha(data), "backup": backup, "mode": old_mode}
    atom(state / "journal.json", json.dumps({"version": VERS, "files": files}).encode())
    syncdir(state.parent)
    try:
        for key, (data, mode) in outputs.items():
            atom(resolve(key), data, mode)
            if sha(regular(resolve(key))) != files[key]["after"]:
                raise ValueError("Install verification failed at " + key)
        atom(state / "installed", b"ok\n")
    except Exception:
        restore(resolve, state)
        raise


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=("install", "rollback"))
    p.add_argument("--hub", type=Path, required=True)
    p.add_argument("--touch", type=Path, required=True)
    p.add_argument("--state", type=Path, required=True)
    p.add_argument("--bundle", type=Path)
    p.add_argument("--baseline", type=Path)
    p.add_argument("--boot-anchor", type=Path)
    p.add_argument("--runtime", type=Path)
    p.add_argument("--slot", type=int, choices=range(1, 5))
    args = p.parse_args()
    try:
        roots = {role: getattr(args, role).resolve(strict=True) for role in ("hub", "touch")}
        state = args.state.resolve()
        paths = [*roots.values(), state]
        if len(set(paths)) != 3 or any(a in b.parents for a in paths for b in paths if a != b):
            raise ValueError("Use three separate, non-nested directories")
        for path in roots.values():
            # A safety sentinel deliberately prevents use against an arbitrary
            # filesystem or a live device. This preview is not a live installer.
            if path == Path("/") or regular(path / ".spotify-bench-root").strip() != VERS.encode():
                raise ValueError("Only tagged disposable bench roots are supported")
        def resolve(key):
            role, name = key.split(":", 1)
            return child(roots[role], name)
        if args.action == "install":
            if any(getattr(args, v) is None for v in ("bundle", "baseline", "boot_anchor", "runtime", "slot")):
                raise ValueError("Install requires a bundle, baseline, boot anchor, runtime inputs, and existing slot")
            install(args, resolve, state)
        else:
            restore(resolve, state)
        print(f"Offline {args.action} verified. No live devices contacted.")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        p.exit(1, f"Stopped: {exc}\n")


if __name__ == "__main__":
    main()
