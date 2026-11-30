#!/usr/bin/env python3
"""Bundle locally built applications, without dependencies or personal state."""
import argparse
import json
from pathlib import Path
from install import VERS, elf_machine, regular, sha, atom

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--native", type=Path, required=True)
p.add_argument("--router", type=Path, required=True)
p.add_argument("--out", type=Path, required=True)
a = p.parse_args()
inputs = {"hub_rf": a.native / "hub_rf", "remote_ui": a.native / "remote_ui", "spotify-hub-router": a.router,
          "start.sh": Path(__file__).with_name("start.sh")}
files = {name: regular(path) for name, path in inputs.items()}
for name, cpu in (("hub_rf", 8), ("remote_ui", 40), ("spotify-hub-router", 8)):
    if elf_machine(files[name]) != cpu:
        p.error("Incorrect architecture: " + name)
a.out.mkdir()
for name, data in files.items():
    atom(a.out / name, data, 0o755)
atom(a.out / "manifest.json", (json.dumps({"version": VERS, "files": {name: sha(data) for name, data in files.items()}}, indent=2) + "\n").encode(), 0o644)
