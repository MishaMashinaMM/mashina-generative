#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Serve the extracted installer on loopback with explicit module MIME types."""
import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


class Handler(SimpleHTTPRequestHandler):
    extensions_map = {
        **SimpleHTTPRequestHandler.extensions_map,
        ".mjs": "text/javascript",
        ".js": "text/javascript",
        ".wasm": "application/wasm",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--directory", type=Path, default=Path(__file__).resolve().parent)
    args = parser.parse_args()
    with ThreadingHTTPServer(("127.0.0.1", args.port),
                             partial(Handler, directory=str(args.directory))) as httpd:
        print(f"Open http://127.0.0.1:{httpd.server_port}/ in Chrome or Edge.", flush=True)
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
