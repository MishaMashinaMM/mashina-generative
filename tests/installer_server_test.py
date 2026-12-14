#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Verify module responses independently of Windows registry MIME defaults."""
import importlib.util
import mimetypes
from pathlib import Path
import tempfile
import threading
from functools import partial
from http.server import ThreadingHTTPServer
from urllib.request import urlopen

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("serve_installer", root / "tools/serve_installer.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
mimetypes.add_type("text/plain", ".mjs")
mimetypes.add_type("text/plain", ".js")
with tempfile.TemporaryDirectory() as directory:
    for suffix in ("mjs", "js"):
        Path(directory, "test." + suffix).write_text("export const x=1;")
    with ThreadingHTTPServer(("127.0.0.1", 0), partial(module.Handler, directory=directory)) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for suffix in ("mjs", "js"):
                with urlopen(f"http://127.0.0.1:{server.server_port}/test.{suffix}") as response:
                    assert response.headers.get_content_type() == "text/javascript"
                    assert response.read() == b"export const x=1;"
        finally:
            server.shutdown()
            thread.join()
print("Explicit JavaScript module MIME test passed")
