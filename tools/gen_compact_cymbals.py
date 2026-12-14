#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Experimental 22.05 kHz cymbal asset profile. Original pinned source
and 44.1 kHz reference generation remain unchanged. Only CI audit uses this.
Windowed-sinc antialias filter, then 2:1 decimation and upstream G.711.
The renderer preserves source playback speed, pitch and envelope duration.
"""
import importlib.util
import math
import sys
from pathlib import Path

def decimate(pcm):
    # 63-tap Hamming-window lowpass, normalized to unity DC.
    # Cutoff 9.7 kHz at source rate 44.1 kHz, before decimation to 22.05 kHz.
    radius = 31
    cutoff = 0.22
    h = []
    for k in range(-radius, radius+1):
        sinc = 2*cutoff if k == 0 else math.sin(2*math.pi*cutoff*k)/(math.pi*k)
        h.append(sinc*(0.54+0.46*math.cos(math.pi*k/radius)))
    total = sum(h)
    h = [v/total for v in h]
    out = []
    for i in range(0,len(pcm),2):
        value = sum(pcm[min(len(pcm)-1,max(0,i+k))]*h[k+radius]
                    for k in range(-radius,radius+1))
        out.append(max(-32768,min(32767,round(value))))
    return out

def main():
    root = Path(sys.argv[1]).resolve()
    out = Path(sys.argv[2])
    spec = importlib.util.spec_from_file_location("pinned_samples",root/"tools/gen_drum_samples.py")
    upstream = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(upstream)
    hdr = ["/* GENERATIVE audit-only compact assets: ER-99 / 9W9 / X0X, GPL-3.0.",
           " * Derived from pinned upstream WAVs by 2:1 filtered decimation. */",
           "#pragma once", "#include <stdint.h>", "#define GENERATIVE_CYMBAL_DIV 2u",
           upstream.arr("int16_t","x0x_mulaw",[upstream.mulaw_dec(i) for i in range(256)],per=16)]
    source_count = compact_count = 0
    for name,filename in upstream.SAMPLES:
        src,_ = upstream.read_wav(upstream.ASSETS/filename)
        dst = decimate(src)
        assert len(dst) == (len(src)+1)//2
        assert any(dst)
        source_count += len(src)
        compact_count += len(dst)
        hdr += [f"#define {name.upper()}_LEN {len(dst)}u",
                upstream.arr("uint8_t",name,[upstream.mulaw_enc(x) for x in dst],per=24)]
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text("\n".join(hdr)+"\n")
    print(f"COMPACT CYMBALS: {source_count} -> {compact_count} bytes, saved {source_count-compact_count}; 22.05 kHz")
if __name__ == "__main__":
    main()
