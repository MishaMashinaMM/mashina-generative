# Building MASHINA GENERATIVE

Development source only. The ordinary inherited `tools/build.py` package entry remains disabled. Use the GENERATIVE target audit and package audit workflows to verify the application slot, RAM and isolated flash layout. The package audit uses the pinned JieLi AC79 toolchain and SDK plus full-rate classic drum source assets; it builds a temporary real package solely for host loader simulation, discards it and publishes text logs only.

No public installer, stock-device migration guarantee, or physical device validation yet. See [storage and ownership notes](generative/STORAGE.md) and [development implementation notes](generative/README.md).

For Web Library development, serve the repository root with `python3 tools/serve_installer.py --directory .` and open `http://127.0.0.1:8000/web/generative-library.html`. No legacy installer or emulator should be used as a GENERATIVE installer.

The standalone device-test artifact uses the SEQUENCER-style root installer and standard `py -m http.server 8000` workflow. Browser module copies are emitted as `.js` with rewritten local imports; repository `.mjs` sources and Node tests are unchanged. No custom server required for the packaged ZIP.
