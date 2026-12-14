/* SPDX-License-Identifier: GPL-3.0-only
 * Portable dependency-closed library bundles. Records are original native
 * wire bytes with CRC32; restore allocates fresh IDs and remaps references.
 * Each object commits transactionally, but the whole batch is not atomic.
 */
import {crc32} from "./link.mjs";
import {decodePattern,decodeSong,resolvePattern} from "./wire.mjs";
const check=(ok,msg)=>{if(!ok)throw new Error(msg);};
const int=(v,a,b,label)=>{check(Number.isInteger(v)&&v>=a&&v<=b,label);return v;};
const u16=(b,o)=>b[o]+256*b[o+1];
const put16=(b,o,v)=>{b[o]=v&255;b[o+1]=v>>>8;};
const signed=x=>x>127?x-256:x;
const types=["","Pattern","Song","Profile","Sound","Project"];
export const typeName=t=>types[t]??"Unknown";
const key=(t,id)=>t+":"+id;
const cap=[0,6180,8220,116,472,1982];
function nameAt(b,o){
    let s="",end=false;
    for(let i=0;i<16;i++){const x=b[o+i];if(!x)end=true;else{check(!end&&x>=32&&x<=126,"Invalid native name");s+=String.fromCharCode(x);}}
    check(s.length>0,"Empty name");return s;
}
function sound(b){
    check(b.length>=24&&b[0]===71&&b[1]===84&&b[2]===1&&b[3]<=3&&b[21]===1,"Invalid GT1 sound");
    const engine=b[3],count=int(b[20],1,128,"Sound parameter count"),aux=[0,155,0,192][engine];
    check(u16(b,22)===aux&&b.length===24+count*2+aux,"Invalid sound size");
    for(let i=0;i<count;i++){let v=u16(b,24+i*2);if(v>=32768)v-=65536;int(v,-128,255,"Sound parameter");}
    const extra=b.subarray(24+2*count);
    if(engine===1)check(extra.every(x=>x<128),"Invalid FM6 data");
    if(engine===3){
        const ac=[0,1,-1,-1,-1,-1,-1,-1,-1,-1,6,7,8,-1,-1,-1];
        for(let i=0;i<16;i++){
            const p=extra.subarray(i*12,i*12+12),m=p[0];
            check(m===7?p[1]===ac[i]:((m===8||m===9)&&p[1]<16),"Invalid drum model");
            check(p.subarray(2).every(x=>x<128),"Invalid pad value");
        }
    }
    return {name:nameAt(b,4),engine};
}
function profile(b){
    check(b.length===116&&b[0]===71&&b[1]===70&&b[2]===1&&b[3]===2,"Invalid GF1 profile");
    check(b[24]<12&&b[25]<7&&b[26]>=1&&b[26]<=32&&b[27]>=1&&b[27]<=12&&(b[28]===4||b[28]===8)&&b[26]*b[27]*1920/b[28]<=65535,"Invalid profile meter");
    check(b.subarray(29,34).every(x=>x<=100)&&u16(b,34)>=20&&u16(b,34)<=300&&b[36]<16&&!b[37]&&!b[38]&&!b[39],"Invalid profile global parameters");
    for(let t=0;t<4;t++){
        const p=b.subarray(40+t*19,59+t*19);
        check(p[0]<9&&p[1]<=p[2]&&p[2]<=127&&p[3]<=100&&p[4]<=100&&p[5]>=1&&p[5]<=100&&p[6]>=1&&p[6]<=127&&p.subarray(7,13).every(x=>x<=100)&&!p[17]&&!p[18],"Invalid profile track");
    }
    return {name:nameAt(b,4)};
}
export function decodeProject(b){
    check(b.length>=28&&b[0]===71&&b[1]===74&&(b[2]===1||b[2]===2)&&!b[3]&&!b[26]&&!b[27],"Invalid GJ1 project");
    let at=28;const routes=[];
    for(let t=0;t<4;t++){
        check(at+8<=b.length&&!b[at+5],"Invalid project track");
        const n=u16(b,at+6);check(at+8+n<=b.length,"Truncated project sound");
        const s=sound(b.subarray(at+8,at+8+n));
        const channel=int(b[at],1,16,"MIDI channel"),level=int(b[at+1],0,127,"Level"),pan=int(b[at+2],0,127,"Pan");
        const mute=!!int(b[at+3],0,1,"Mute"),transpose=int(signed(b[at+4]),-36,36,"Transpose");
        routes.push({name:"T"+(t+1)+" "+s.name,channel,level,pan,mute,transpose,drum:s.engine===3,engine:s.engine});
        at+=8+n;
    }
    let output=0,globals=null;
    if(b[2]===2){
        check(b.length-at===34&&b[at]<=2&&!b[at+1],"Invalid project global block");
        output=b[at];globals=[];
        for(let i=0;i<16;i++){let v=u16(b,at+2+2*i);if(v>=32768)v-=65536;globals.push(int(v,-128,255,"Global parameter"));}
        at+=34;
    }
    check(at===b.length,"Trailing project data");
    return {name:nameAt(b,4),pattern:u16(b,20),song:u16(b,22),profile:u16(b,24),routes,output,globals};
}
export function describe(type,b){
    int(type,1,5,"Object type");check(b instanceof Uint8Array&&b.length<=cap[type],"Invalid record size");
    if(type===1){const p=decodePattern(b);resolvePattern(b);return {...p,detail:p.bars+" bars · "+p.bpm+" BPM · "+p.tracks.reduce((n,t)=>n+t.length,0)+" notes",refs:[]};}
    if(type===2){const s=decodeSong(b);return {...s,detail:s.rows.length+" rows · "+s.bpm+" BPM",refs:[...new Set(s.rows.map(r=>r.pattern))].map(id=>({type:1,id}))};}
    if(type===3)return {...profile(b),detail:"Generation rules",refs:[]};
    if(type===4){const s=sound(b);return {...s,detail:["ANALOG","FM6","LOFI","DRUM"][s.engine],refs:[]};}
    const p=decodeProject(b);
    return {...p,detail:"Four sound snapshots",refs:[{type:1,id:p.pattern},{type:2,id:p.song},{type:3,id:p.profile}].filter(x=>x.id)};
}
export function closure(records,selected){
    const all=new Map(records.map(r=>[key(r.type,r.id),r])),done=new Map();
    const visit=(t,id)=>{
        const k=key(t,id);if(done.has(k))return;
        const r=all.get(k);check(r,"Missing dependency "+k);
        const desc=describe(r.type,r.bytes);
        for(const d of desc.refs)visit(d.type,d.id);
        done.set(k,r);
    };
    for(const r of selected)visit(r.type,r.id);
    return [...done.values()].sort((a,b)=>a.type-b.type||a.id-b.id);
}
function toHex(b){return Array.from(b,x=>x.toString(16).padStart(2,"0")).join("");}
function fromHex(s){
    check(typeof s==="string"&&s.length<=16440&&s.length%2===0&&/^[0-9a-f]*$/i.test(s),"Invalid object hex");
    return Uint8Array.from({length:s.length/2},(_,i)=>parseInt(s.slice(i*2,i*2+2),16));
}
export function encodeBundle(records,selected=records){
    const included=closure(records,selected);
    return JSON.stringify({format:"MASHINA-GENERATIVE",version:1,records:included.map(r=>({type:r.type,id:r.id,crc:crc32(r.bytes),data:toHex(r.bytes)}))},null,2);
}
export function decodeBundle(text){
    check(typeof text==="string"&&text.length<=4*1024*1024,"Bundle too large");
    const b=JSON.parse(text);
    check(b&&b.format==="MASHINA-GENERATIVE"&&b.version===1&&Array.isArray(b.records)&&b.records.length<=10000,"Invalid GENERATIVE bundle");
    const seen=new Set();let total=0;
    const records=b.records.map(r=>{
        const type=int(r.type,1,5,"Object type"),id=int(r.id,1,65535,"Object ID"),k=key(type,id),bytes=fromHex(r.data);
        check(!seen.has(k),"Duplicate "+k);seen.add(k);
        check(crc32(bytes)===int(r.crc,0,0xffffffff,"CRC"),"CRC mismatch "+k);
        total+=bytes.length;check(total<=262144,"Bundle exceeds logical storage");
        describe(type,bytes);return {type,id,bytes};
    });
    return closure(records,records);
}
export function remapRecord(record,ids){
    const b=record.bytes.slice();
    const ref=(t,o)=>{const old=u16(b,o);if(old){const next=ids.get(key(t,old));check(next,"Unrestored dependency "+key(t,old));put16(b,o,next);}};
    if(record.type===2)for(let i=0;i<u16(b,24);i++)ref(1,28+8*i);
    if(record.type===5){ref(1,20);ref(2,22);ref(3,24);}
    return b;
}
/* Caller confirms additive restore. A completed object remains saved after
 * later failure; the error carries acknowledged mappings for recovery. */
export async function restoreBundle(link,records,onProgress=()=>{}){
    const ordered=closure(records,records),ids=new Map(),total=ordered.length;
    for(let i=0;i<total;i++){
        const r=ordered[i],b=remapRecord(r,ids);
        try{
            const id=await link.upload(r.type,b,(n,max)=>onProgress({index:i,total,record:r,n,max}));
            ids.set(key(r.type,r.id),id);onProgress({index:i+1,total,record:r,n:b.length,max:b.length});
        }catch(e){e.completed=ids;throw e;}
    }
    return ids;
}
