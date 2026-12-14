#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Standalone GENERATIVE preview: follow the SEQUENCER device-test ZIP layout.
Keep .mjs source/tests in the repository, emit .js browser modules to avoid
Windows registry-dependent .mjs MIME types in the standard HTTP server.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NAME = "mashina-generative-0.1-test.fwsc"
PRODUCT = "FM-1_940"
VERSION = "v0.1-test"


def assemble_browser(out):
    (out / "web").mkdir(parents=True, exist_ok=True)
    (out / "generative").mkdir(exist_ok=True)
    # Node uses the same emitted browser modules in the package checks.
    (out / "package.json").write_text('{"private":true,"type":"module"}\n')
    def emit(source, destination):
        s = (ROOT / source).read_text(encoding="utf-8")
        s = re.sub(r'\.mjs(?=["\'])', ".js", s)
        (out / destination).write_text(s, encoding="utf-8")

    emit("web/generative-installer.html", "index.html")
    emit("web/generative-library.html", "web/generative-library.html")
    for name in ("generative-installer.mjs", "generative-installer-progress.mjs",
                 "generative-library.mjs", "fm1pkg.js", "fm1ota.js"):
        emit("web/" + name, "web/" + Path(name).with_suffix(".js").name)
    for p in sorted((ROOT / "generative").glob("*.mjs")):
        emit(p.relative_to(ROOT), "generative/" + p.with_suffix(".js").name)

    # Each served import and script src must resolve inside the ZIP.
    for p in [out / "index.html", *out.glob("web/*.html"),
              *out.glob("web/*.js"), *out.glob("generative/*.js")]:
        source = p.read_text(encoding="utf-8")
        refs = re.findall(r'(?:from\s+|src=)["\']([^"\']+)["\']', source)
        for ref in refs:
            if ref.startswith(("http:", "https:", "data:")):
                continue
            assert not ref.endswith(".mjs"), (p, ref)
            if ref.endswith(".js"):
                assert (p.parent / ref).is_file(), (p, ref)
        if p.suffix == ".js":
            subprocess.run(["node", "--check", str(p.resolve())], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    fw = out / "firmware"
    fw.mkdir(parents=True, exist_ok=True)
    raw = args.package.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    (fw / NAME).write_bytes(raw)
    (fw / "manifest.json").write_text(json.dumps({
        "product": PRODUCT, "version": VERSION, "file": NAME,
        "sha256": digest, "commit": os.environ.get("GITHUB_SHA", "local")
    }, indent=2) + "\n", encoding="utf-8")
    (fw / "SHA256SUMS").write_text(digest + "  " + NAME + "\n")
    (fw / "SOURCE_COMMIT").write_text(os.environ.get("GITHUB_SHA", "local") + "\n")
    assemble_browser(out)
    subprocess.run(["node", "--input-type=module", "-e", """
import fs from 'node:fs';
import assert from 'node:assert/strict';
import {Package,productOf,logicalImage,sha256hex} from './web/fm1pkg.js';
const meta=JSON.parse(fs.readFileSync('firmware/manifest.json','utf8'));
const raw=new Uint8Array(fs.readFileSync('firmware/'+meta.file));
const p=new Package(raw);
assert.equal(productOf(raw),meta.product);assert.equal(p.product,'FM-1_940');
assert.equal(await sha256hex(raw),meta.sha256);
assert.equal(p.flashSize,0x93000);assert.equal(p.appBase,0x4000);
assert.equal(logicalImage(raw).length,raw.length-20);
assert.ok(p.entries.some(e=>e.name==='ota.bin'));
await import('./generative/bundle.js');
await import('./generative/midi_import.js');
await import('./web/generative-installer-progress.js');
console.log('PASS: packaged FM1 identity, hash, layout and browser module graph');
"""], cwd=out, check=True)
    shutil.copy(ROOT / "generative/DEVICE-TEST.md", out / "READ-ME-FIRST.md")
    print("PASS: standard standalone installer ZIP layout")


if __name__ == "__main__":
    main()
