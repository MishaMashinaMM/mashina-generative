#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Test packaged browser assets using the standard, unmodified HTTP handler."""
import importlib.util
import mimetypes
import tempfile
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.request import urlopen

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("packager", root / "tools/package_generative_device_test.py")
packager = importlib.util.module_from_spec(spec)
spec.loader.exec_module(packager)
# Reproduce the reported Windows registry MIME mapping. .js uses the normal
# MIME type provided by Python, while .mjs is deliberately incorrect.
mimetypes.add_type("text/plain", ".mjs")
with tempfile.TemporaryDirectory() as directory:
    out = Path(directory)
    packager.assemble_browser(out)
    assert not list(out.rglob("*.mjs"))
    with ThreadingHTTPServer(("127.0.0.1", 0),
                             partial(SimpleHTTPRequestHandler, directory=directory)) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            for file in out.rglob("*.js"):
                with urlopen(f"http://127.0.0.1:{server.server_port}/{file.relative_to(out).as_posix()}") as response:
                    assert response.headers.get_content_type() in ("text/javascript", "application/javascript"), file
                    assert response.read() == file.read_bytes()
            for file in ("index.html", "web/generative-library.html"):
                with urlopen(f"http://127.0.0.1:{server.server_port}/{file}") as response:
                    assert response.status == 200
                    assert b".mjs" not in response.read()
        finally:
            server.shutdown()
            worker.join()
print("PASS: plain HTTP server serves all packaged installer/library modules despite bad .mjs MIME mapping")
