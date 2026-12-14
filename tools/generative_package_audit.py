#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Non-distributable real package audit. Never publishes the generated file."""
import hashlib
import os
from pathlib import Path
import sys
import build as b
import fm1pkg_make as p

flags = {
    "MASHINA_GENERATIVE_PLATFORM": "1",
    "MASHINA_GENERATIVE_HYBRID": "1",
    "MASHINA_GENERATIVE_TARGET": "1",
    "MASHINA_GENERATIVE_LEAN_AUDIT": "1",
    "MASHINA_GENERATIVE_RUNTIME": "1",
    "MASHINA_GENERATIVE_COMPACT_CYMBALS": "0",
    "MASHINA_BLE_EXPERIMENT": "1",
    "FELUCCA_FLASH": "1",
    "FELUCCA_NO_SEQUENCER": "1",
    "FELUCCA_OTA": "0",
    "FELUCCA_LIB96": "0",
    "FELUCCA_LIB32": "0",
    "FELUCCA_LIB32_WRITE": "0",
    "FELUCCA_PROJECT_REFS": "0",
    "FELUCCA_PROJECT_REFS_WRITE": "0",
    "FELUCCA_PROJECT_REFS_FORMAT": "0",
    "FELUCCA_CLEAN_INSTALL_LAYOUT": "0",
    "FELUCCA_PUBLIC_LAYOUT": "0",
    "FELUCCA_INITIALIZED_UPDATE": "0",
    "FELUCCA_FLASH_DIAG": "0",
}
for k, v in flags.items():
    if os.environ.get(k, v) != v:
        raise SystemExit(f"Unexpected {k}; package audit requires {v}")
    os.environ[k] = v
b.PRODUCT = "FM-1_940"
b.VERSION = "v0.1-audit"
for rel, sha in b.SDK_SHA256.items():
    if hashlib.sha256(p.sdk_file(rel)).hexdigest() != sha:
        raise SystemExit(f"Unverified SDK file: {rel}")
b.generate()
ota = b.build_loader()
img, syms, dis, rt = b.build_app()
errors, notes = b.check(img, syms, dis, rt)
errors += b.mmio_check()
for n in notes: print("OK", n)
for e in errors: print("FAIL", e)
if errors: raise SystemExit("Application audit failed")
flash = p.flash_image(img, p.KEY, p.GENERATIVE_LAYOUT_TAG)
assert len(flash) == p.FLASH_SIZE == 0x93000
tag = bytearray(flash[0x40e0:0x4100])
p.sfc(tag, 0, len(tag), -0xe0, p.KEY)
assert tag == p.GENERATIVE_LAYOUT_TAG
pkg = p.ufw(flash, ota, b.PRODUCT)
identity = "".join(chr((pkg[i*48+47]-i-1)&255) for i in range(20) if pkg[i*48+47]!=0x7d)
assert identity == b.PRODUCT
out = Path(sys.argv[1])
out.write_bytes(pkg)
print("AUDIT ONLY", identity, len(pkg), "SHA256", hashlib.sha256(pkg).hexdigest())
