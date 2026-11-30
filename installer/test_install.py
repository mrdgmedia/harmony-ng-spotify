import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from install import BASES, BOOT, VERS, sha

HERE = Path(__file__).resolve().parent


def elf(machine, tag):
    x = bytearray(52)
    x[:6] = b"\x7fELF\x01\x01"
    x[18:20] = machine.to_bytes(2, "little")
    return bytes(x) + tag


class Bench(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.hub, self.touch, self.state, self.native, self.runtime, self.bundle = [
            self.root / x for x in "hub touch state native runtime bundle".split()
        ]
        for path in (self.hub, self.touch, self.native, self.runtime):
            path.mkdir()
        for path in (self.hub, self.touch):
            (path / ".spotify-bench-root").write_text(VERS)
        self.originals = {
            BASES[0]: elf(8, b"original"),
            BASES[1]: elf(40, b"original"),
            BOOT: b"#!/bin/sh\necho started\n# ready\nexit 0\n",
            "hub:data/harmony/settings": b"unchanged",
            "touch:data/pairing": b"unchanged",
        }
        for key, data in self.originals.items():
            self.put(self.file(key), data)
        self.file(BASES[0]).chmod(0o750)
        (self.root / "baseline").write_text(json.dumps({key: sha(self.originals[key]) for key in BASES}))
        (self.root / "anchor").write_text("# ready\n")
        self.put(self.native / "hub_rf", elf(8, b"release"))
        self.put(self.native / "remote_ui", elf(40, b"release"))
        self.put(self.native / "router", elf(8, b"router"))
        self.run_cli("package.py", "--native", self.native, "--router", self.native / "router", "--out", self.bundle)
        for name, data in {
            "client": b"0" * 32,
            "refresh": b"offline-test",
            "cacert.pem": b"-----BEGIN CERTIFICATE-----\nfixture\n",
            "hub_fetch": elf(8, b"fixture"),
            "libbearssl.so.0": elf(8, b"fixture"),
        }.items():
            self.put(self.runtime / name, data)

    def put(self, path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def file(self, key):
        role, suffix = key.split(":")
        return getattr(self, role) / suffix

    def run_cli(self, script, *args, ok=True):
        r = subprocess.run([sys.executable, HERE / script, *args], capture_output=True, text=True)
        self.assertEqual(r.returncode == 0, ok, r.stdout + r.stderr)
        return r

    def apply(self, action="install", ok=True):
        return self.run_cli("install.py", action, "--hub", self.hub, "--touch", self.touch, "--state", self.state,
                            "--runtime", self.runtime, "--bundle", self.bundle, "--slot", "4",
                            "--baseline", self.root / "baseline", "--boot-anchor", self.root / "anchor", ok=ok)

    def assert_originals(self):
        for key, data in self.originals.items():
            self.assertEqual(self.file(key).read_bytes(), data)
        self.assertEqual(self.file(BASES[0]).stat().st_mode & 0o777, 0o750)

    def test_clean_install_then_exact_rollback(self):
        self.apply()
        self.assertEqual(self.file(BASES[0]).read_bytes(), (self.bundle / "hub_rf").read_bytes())
        self.assertEqual(self.file(BASES[1]).read_bytes(), (self.bundle / "remote_ui").read_bytes())
        parent = self.hub / "data/harmony/spotify-direct"
        key = (parent / "local.key").read_text().strip()
        self.assertIn(key, (parent.parent / "spotify_pair.peer").read_text())
        self.assertEqual((parent / "refresh").stat().st_mode & 0o777, 0o600)
        (parent / "refresh").write_bytes(b"rotated-token")
        self.apply("rollback")
        self.apply("rollback")  # idempotence
        self.assertFalse(parent.exists())
        self.assert_originals()

    def test_mixed_mode_leaves_ha_peer_unchanged(self):
        key = "hub:data/harmony/now_playing.peer"
        self.originals[key] = b"192.0.2.2 80 " + b"a" * 64 + b"\n"
        self.put(self.file(key), self.originals[key])
        self.file(key).chmod(0o600)
        self.apply()
        self.assertFalse((self.hub / "data/harmony/spotify-direct/local.key").exists())
        self.assertIn(b"a" * 64, (self.hub / "data/harmony/spotify_pair.peer").read_bytes())
        self.apply("rollback")
        self.assert_originals()

    def test_mismatched_baseline_refuses_before_any_write(self):
        self.file(BASES[0]).write_bytes(b"another firmware")
        self.assertIn("Baseline mismatch", self.apply(ok=False).stderr)
        self.assertFalse(self.state.exists())
        self.assertEqual(self.file(BASES[1]).read_bytes(), self.originals[BASES[1]])

    def test_corrupt_package_refuses_before_any_write(self):
        with (self.bundle / "remote_ui").open("ab") as f:
            f.write(b"corrupt")
        self.assertIn("Invalid application", self.apply(ok=False).stderr)
        self.assertFalse(self.state.exists())
        self.assert_originals()

    def test_missing_runtime_refuses_before_any_write(self):
        (self.runtime / "hub_fetch").unlink()
        self.apply(ok=False)
        self.assertFalse(self.state.exists())
        self.assert_originals()

    def test_partial_install_can_be_rolled_back(self):
        self.apply()
        self.file(BASES[0]).write_bytes(self.originals[BASES[0]])
        self.file(BASES[0]).chmod(0o750)
        (self.state / "installed").unlink()
        self.apply("rollback")
        self.assert_originals()

    def test_later_admin_edit_stops_rollback_without_writes(self):
        self.apply()
        self.file(BOOT).write_bytes(b"new admin edit")
        self.assertIn("changed since install", self.apply("rollback", ok=False).stderr)
        self.assertEqual(self.file(BASES[1]).read_bytes(), (self.bundle / "remote_ui").read_bytes())

    def test_tampered_backup_stops_rollback(self):
        self.apply()
        journal = json.loads((self.state / "journal.json").read_text())
        (self.state / journal["files"][BOOT]["backup"]).write_bytes(b"wrong")
        self.assertIn("Corrupt backup", self.apply("rollback", ok=False).stderr)
        self.assertEqual(self.file(BASES[1]).read_bytes(), (self.bundle / "remote_ui").read_bytes())

    def test_refuses_symlinks_and_live_roots(self):
        target = self.file(BASES[0])
        target.unlink()
        target.symlink_to(self.file(BASES[1]))
        self.assertIn("Symlink refused", self.apply(ok=False).stderr)
        self.assertFalse(self.state.exists())
        (self.hub / ".spotify-bench-root").unlink()
        self.apply(ok=False)
        self.assertFalse(self.state.exists())


if __name__ == "__main__":
    unittest.main()
