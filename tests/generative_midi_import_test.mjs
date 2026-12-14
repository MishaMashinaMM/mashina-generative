/* SPDX-License-Identifier: GPL-3.0-only */
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {encodeMidi} from "../generative/midi.mjs";
import {decodePattern,encodePattern,resolvePattern,exportPatternMidi} from "../generative/wire.mjs";
import {readMidi,importPattern} from "../generative/midi_import.mjs";
const a=new Uint8Array(readFileSync(process.argv[2])),p=decodePattern(a);
assert.deepEqual(encodePattern(p),a);
for(const type of [0,1]){
    const src=exportPatternMidi(a,undefined,type),parsed=readMidi(src);
    assert.equal(parsed.format,type);assert.equal(parsed.groups.length,3);
    const mapping=Object.fromEntries(parsed.groups.map(g=>[g.id,g.channel===10?3:g.channel-1]));
    const out=importPattern(src,{name:p.name,mapping});
    assert.deepEqual(out.bytes,a);assert.deepEqual(out.sourceChannels,[[1],[2],[],[10]]);
    for(let i=0;i<src.length;i++)assert.throws(()=>readMidi(src.subarray(0,i)),RangeError);
}
const one=encodeMidi({lengthTicks:1920,bpm:120,meter:[4,4],tracks:[{channel:1,notes:[{start:0,dur:120,pitch:60,vel:100}]}]});
const changed=encodeMidi({lengthTicks:1920,tempos:[{at:0,bpm:120},{at:960,bpm:90}],tracks:[{channel:1,notes:[]}]});
assert.throws(()=>importPattern(changed),/tempo changes/);
const meter=encodeMidi({lengthTicks:1920,meters:[{at:0,beats:4,unit:4},{at:960,beats:3,unit:4}],tracks:[{channel:1,notes:[]}]});
assert.throws(()=>importPattern(meter),/meter changes/);
function smf(body,division=480){
    const b=new Uint8Array(22+body.length);b.set([77,84,104,100,0,0,0,6,0,0,0,1,division>>8,division&255,77,84,114,107,0,0,body.length>>8,body.length&255]);b.set(body,22);return b;
}
const running=smf([0,144,60,100,120,60,0,0,62,90,120,62,0,0,255,47,0]);
assert.deepEqual(importPattern(running).pattern.tracks[0],[{start:0,dur:120,pitch:60,vel:100},{start:120,dur:120,pitch:62,vel:90}]);
const control=smf([0,176,64,127,0,144,60,100,120,128,60,0,0,255,47,0]);
assert.throws(()=>importPattern(control),/unsupported data/);
assert(importPattern(control,{allowLossy:true}).warnings.some(w=>w.includes("sustain")));
const offgrid=smf([1,144,60,100,120,128,60,0,0,255,47,0],1000);
assert.throws(()=>importPattern(offgrid),/not exactly representable/);
assert(importPattern(offgrid,{allowRounding:true}).warnings.some(w=>w.includes("nearest")));
const over=smf([0,144,60,100,1,144,60,90,1,128,60,0,1,128,60,0,0,255,47,0]);
assert.throws(()=>readMidi(over),/overlapping/);
const five=smf([...Array.from({length:5},(_,i)=>[0,144+i,60,100,120,128+i,60,0]).flat(),0,255,47,0]);
assert.throws(()=>importPattern(five),/explicit mapping/);
const mapped=importPattern(five,{mapping:{"0:1":0,"0:2":1,"0:3":2,"0:4":3,"0:5":null}});
assert.equal(mapped.pattern.tracks.flat().length,4);
assert(mapped.warnings.some(w=>w.includes("Omitted")));
const long=encodeMidi({lengthTicks:70000,bpm:120,tracks:[{channel:1,notes:[]}]});
assert.throws(()=>importPattern(long),/32 pattern bars|tick length/);
console.log("MIDI import: Type 0/1 round trip to C-produced GP1, running status, explicit mapping, loss and timing guards passed");
