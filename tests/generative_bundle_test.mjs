import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {describe,decodeProject,encodeBundle,decodeBundle,restoreBundle,closure} from "../generative/bundle.mjs";
const a=new Uint8Array(readFileSync(process.argv[2])),b=new Uint8Array(readFileSync(process.argv[3])),s=new Uint8Array(readFileSync(process.argv[4]));
const snd=(e)=>{const n=[0,155,0,192][e],b=new Uint8Array(26+n);b.set([71,84,1,e,83]);b[20]=1;b[21]=1;b[22]=n;
    if(e===3)for(let i=0;i<16;i++){b[26+12*i]=9;b[27+12*i]=0;b[28+12*i]=100;b[29+12*i]=64;}
    return b;};
const sounds=[0,1,2,3].map(snd),p=new Uint8Array(28+sounds.reduce((n,x)=>n+8+x.length,0));
p.set([71,74,1,0,80]);p[20]=1;p[22]=7;
let at=28;for(let t=0;t<4;t++){const x=sounds[t];p.set([t===3?10:t+1,100,64,t===1?1:0,t===0?12:0,0,x.length&255,x.length>>>8],at);p.set(x,at+8);at+=8+x.length;}
const records=[{type:1,id:1,bytes:a},{type:1,id:2,bytes:b},{type:2,id:7,bytes:s},{type:5,id:8,bytes:p},{type:4,id:22,bytes:sounds[2]}];
const p2=new Uint8Array(p.length+34);p2.set(p);p2[2]=2;p2[p.length]=2;p2[p.length+2]=244;p2[p.length+3]=255;
assert.equal(decodeProject(p2).output,2);assert.equal(decodeProject(p2).globals[0],-12);
const project=decodeProject(p);assert.equal(project.routes[0].transpose,12);assert.equal(project.routes[1].mute,true);assert.equal(project.routes[3].drum,true);
const closed=closure(records,[records[3]]);assert.equal(closed.length,4);
const packed=encodeBundle(records,[records[3]]),decoded=decodeBundle(packed);assert.equal(decoded.length,4);
assert.throws(()=>decodeBundle(packed.replace(/"crc": \d+/, '"crc": 0')),/CRC/);
assert.throws(()=>closure(records.slice(1),[records[3]]),/Missing/);
let sent=[];const ids=await restoreBundle({upload:async(type,bytes)=>{sent.push({type,bytes});return 100+sent.length;}},decoded);
assert.equal(ids.get("5:8"),104);assert.equal(decodeProject(sent[3].bytes).pattern,101);assert.equal(decodeProject(sent[3].bytes).song,103);
assert.deepEqual(describe(2,sent[2].bytes).refs.map(x=>x.id),[101,102]);
let failed;try{await restoreBundle({upload:async(t)=>{if(t===2)throw new Error("full");return 10;}},decoded);}catch(e){failed=e;}
assert.equal(failed.completed.size,2);
console.log("Bundle CRC, project routing, dependency closure, restore ID remapping and partial failure passed");
