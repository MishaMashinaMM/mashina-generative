import assert from "node:assert/strict";
import {crc32,frame,parseFrame,CMD} from "../generative/link.mjs";
assert.equal(crc32(new TextEncoder().encode("123456789")),0xcbf43926);
const bytes=Uint8Array.from({length:96},(_,i)=>(i*29)&255);
const f=frame(CMD.DATA,65535,bytes);
assert.deepEqual(parseFrame(f),{cmd:CMD.DATA,seq:65535,body:bytes});
const bad=f.slice();bad[8]^=1;assert.throws(()=>parseFrame(bad),/CRC/);
for(let i=0;i<f.length;i++)assert.throws(()=>parseFrame(f.subarray(0,i)));
console.log("GN1 JS framing and CRC passed");
