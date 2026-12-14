/* SPDX-License-Identifier: GPL-3.0-only */
import assert from "node:assert/strict";
import {encodeMidi,PPQN} from "../generative/midi.mjs";
function decode(data){
    const d=new DataView(data.buffer,data.byteOffset,data.byteLength),txt=new TextDecoder();
    let at=0;
    function u8(){assert(at<data.length);return data[at++];}
    function u32(){const n=d.getUint32(at);at+=4;return n;}
    function id(){const s=txt.decode(data.subarray(at,at+4));at+=4;return s;}
    function vlq(){let n=0,b,count=0;do{b=u8();n=n*128+(b&127);assert(++count<=4);}while(b&128);return n;}
    assert.equal(id(),"MThd");assert.equal(u32(),6);
    const type=d.getUint16(at),n=d.getUint16(at+2),division=d.getUint16(at+4);at+=6;
    const tracks=[];
    for(let i=0;i<n;i++){
        assert.equal(id(),"MTrk");const len=u32(),end=at+len;let tick=0;const ev=[];
        while(at<end){
            tick+=vlq();const status=u8();
            if(status===255){const type=u8(),n=vlq(),bytes=Array.from(data.subarray(at,at+n));at+=n;ev.push({tick,status,type,bytes});}
            else{assert([128,144].includes(status&240));ev.push({tick,status,pitch:u8(),vel:u8()});}
        }
        assert.equal(at,end);assert.equal(ev.at(-1).type,47);tracks.push(ev);
    }
    assert.equal(at,data.length);return {type,division,tracks};
}
const p={lengthTicks:1920,tempos:[{at:0,bpm:120},{at:960,bpm:90}],meter:[4,4],tracks:[
    {name:"Bass",channel:1,notes:[{start:0,dur:480,pitch:36,vel:100},{start:480,dur:120,pitch:36,vel:80}]},
    {name:"Drums",channel:10,notes:[{start:120,dur:60,pitch:42,vel:93}]}
]};
for(const type of [0,1]){
    const bytes=encodeMidi(p,type),f=decode(bytes);
    assert.deepEqual(bytes,encodeMidi(p,type));
    assert.equal(f.type,type);assert.equal(f.division,PPQN);assert.equal(f.tracks.length,type?3:1);
    for(const t of f.tracks)assert.equal(t.at(-1).tick,1920);
    assert.deepEqual(f.tracks[0].filter(e=>e.type===81).map(e=>[e.tick,e.bytes]),[[0,[7,161,32]],[960,[10,44,43]]]);
    const bass=f.tracks[type?1:0].filter(e=>e.pitch===36);
    assert.deepEqual(bass.map(e=>[e.tick,e.status,e.vel]),[[0,144,100],[480,128,0],[480,144,80],[600,128,0]]);
    const drums=f.tracks[type?2:0].find(e=>e.pitch===42);
    assert.equal(drums.status,153);assert.equal(drums.tick,120);
}
assert.throws(()=>encodeMidi({...p,lengthTicks:10}),RangeError);
assert.throws(()=>encodeMidi({...p,tracks:[{channel:1,notes:[{start:0,dur:20,pitch:60,vel:90},{start:10,dur:20,pitch:60,vel:90}]}]}),/overlapping/);
assert.throws(()=>encodeMidi({...p,tracks:[{channel:17,notes:[]}]}),RangeError);
assert.throws(()=>encodeMidi({...p,tempos:[{at:1,bpm:120}]}),RangeError);
assert.equal(decode(encodeMidi({lengthTicks:200000,bpm:120,tracks:[{channel:1,notes:[]}]})).tracks[1].at(-1).tick,200000);
console.log("GENERATIVE static MIDI Type 0/1 export tests passed");
