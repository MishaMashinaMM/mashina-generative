/* SPDX-License-Identifier: GPL-3.0-only
 * Web Library wire readers for GENERATIVE GP1 / GS1. These are static
 * musical objects, not procedural descriptions. No Web MIDI dependency.
 */
import {encodeMidi,PPQN} from "./midi.mjs";
function check(ok,msg){if(!ok)throw new RangeError(msg);}
function int(v,a,b,label){check(Number.isInteger(v)&&v>=a&&v<=b,label);return v;}
function bytes(b){check(b instanceof Uint8Array,"expected Uint8Array");return b;}
function u16(b,o){return b[o]+256*b[o+1];}
function name(b,o){
    let s="",ended=false;
    for(let i=0;i<16;i++){const c=b[o+i];if(!c)ended=true;else{check(!ended&&c>=32&&c<=126,"invalid name");s+=String.fromCharCode(c);}}
    check(s.length>0,"empty name");return s;
}
function length(bars,beats,unit){
    int(bars,1,32,"bars");int(beats,1,12,"beats");check(unit===4||unit===8,"meter denominator");
    return int(bars*beats*PPQN*4/unit,1,65535,"pattern tick length");
}
function leb(b,state){
    let v=0;
    for(let i=0;i<3;i++){
        check(state.at<b.length,"truncated variable integer");
        const x=b[state.at++];v+=(x&127)*2**(7*i);
        if(!(x&128)){check(v<=65535&&(!i||x),"noncanonical variable integer");return v;}
    }
    throw new RangeError("variable integer overflow");
}
export function decodePattern(input){
    const b=bytes(input);
    check(b.length>=36&&b[0]===71&&b[1]===80&&b[2]===1,"GP1 header");
    const bars=b[3],beats=b[4],unit=b[5],lengthTicks=length(bars,beats,unit),bpm=int(u16(b,6),20,300,"pattern BPM");
    const title=name(b,8),modes=b[32],state={at:36},tracks=[];
    check(modes<16&&!b[33]&&!b[34]&&!b[35],"GP1 reserved fields");
    for(let t=0;t<4;t++){
        const count=int(u16(b,24+2*t),0,256,"pattern track note count"),notes=[];
        let prev=0;
        for(let i=0;i<count;i++){
            let start,dur;
            if(modes&(1<<t)){start=prev+leb(b,state);dur=leb(b,state);}
            else{check(state.at+4<=b.length,"truncated fixed note");start=u16(b,state.at);dur=u16(b,state.at+2);state.at+=4;}
            check(state.at+2<=b.length,"truncated note");
            const pitch=b[state.at++],vel=b[state.at++];
            int(start,prev,lengthTicks-1,"note start");int(dur,1,lengthTicks-start,"note duration");
            int(pitch,0,127,"note pitch");int(vel,1,127,"note velocity");
            notes.push({start,dur,pitch,vel});prev=start;
        }
        tracks.push(notes);
    }
    check(state.at===b.length,"trailing pattern data");
    return {name:title,bars,beats,unit,lengthTicks,bpm,tracks};
}
export function decodeSong(input){
    const b=bytes(input);
    check(b.length>=28&&b[0]===71&&b[1]===83&&b[2]===1&&b[3]<=1&&!b[26]&&!b[27],"GS1 header");
    const title=name(b,4),bpm=int(u16(b,20),20,300,"song BPM"),passes=int(u16(b,22),1,127,"passes"),count=int(u16(b,24),0,1024,"song rows"),rows=[];
    check(b.length===28+count*8,"song payload length");
    for(let i=0;i<count;i++){
        const o=28+8*i,pattern=int(u16(b,o),1,65535,"pattern ID"),repeat=int(u16(b,o+2),1,127,"row repeats"),tempo=u16(b,o+4),transpose=b[o+6]>127?b[o+6]-256:b[o+6];
        check(!b[o+7],"row reserved field");if(tempo)int(tempo,20,300,"BPM override");int(transpose,-36,36,"row transpose");
        rows.push({pattern,repeat,bpm:tempo,transpose});
    }
    return {name:title,bpm,passes,loop:!!b[3],rows};
}
export const defaultRoutes=()=>[1,2,3,10].map((channel,t)=>({name:"T"+(t+1),channel,mute:false,transpose:0,drum:t===3}));
function routesOf(routes){
    check(Array.isArray(routes)&&routes.length===4,"four track routes required");
    return routes.map((r,t)=>{
        check(r&&typeof r==="object","invalid track route");
        const name=r.name??"T"+(t+1);check(typeof name==="string"&&name.length<=128,"track name");
        check(typeof r.mute==="boolean"&&typeof r.drum==="boolean","track flags");
        return {name,channel:int(r.channel,1,16,"MIDI channel"),mute:r.mute,drum:r.drum,transpose:int(r.transpose,-36,36,"track transpose")};
    });
}
function empty(routes){return {lengthTicks:0,tempos:[],meters:[],tracks:routes.map(r=>({name:r.name,channel:r.channel,notes:[]}))};}
function append(out,p,routes,bpm,transpose,repeat,budget){
    const n=p.lengthTicks*repeat;
    check(out.lengthTicks+n<=0x0fffffff,"MIDI export exceeds tick budget");
    const trans=routes.map(r=>r.drum?0:int(r.transpose+transpose,-36,36,"effective transpose"));
    let added=0;
    for(let t=0;t<4;t++)if(!routes[t].mute){
        let until=new Int32Array(128);
        for(const v of p.tracks[t]){
            const pitch=v.pitch+trans[t];if(pitch<0||pitch>127)continue;
            check(v.start>=until[pitch],"overlapping note in pattern");until[pitch]=v.start+v.dur;added++;
        }
    }
    check(budget.used+added*repeat<=budget.limit,"MIDI export exceeds note budget");budget.used+=added*repeat;
    for(let i=0;i<repeat;i++){
        const at=out.lengthTicks,tempo=out.tempos.at(-1),meter=out.meters.at(-1);
        if(!tempo||tempo.bpm!==bpm)out.tempos.push({at,bpm});
        if(!meter||meter.beats!==p.beats||meter.unit!==p.unit)out.meters.push({at,beats:p.beats,unit:p.unit});
        for(let t=0;t<4;t++)if(!routes[t].mute)for(const v of p.tracks[t]){
            const pitch=v.pitch+trans[t];if(pitch<0||pitch>127)continue;
            out.tracks[t].notes.push({start:at+v.start,dur:v.dur,pitch,vel:v.vel});
        }
        out.lengthTicks+=p.lengthTicks;
    }
}
export function resolvePattern(input,routes=defaultRoutes()){
    const p=decodePattern(input),r=routesOf(routes),out=empty(r);
    append(out,p,r,p.bpm,0,1,{used:0,limit:1024});return out;
}
/* A LOOP song is infinite on device. Export one complete traversal by
 * default, or an explicitly requested finite count. Finite REPEAT songs
 * export their saved pass count by default. Missing IDs are errors. */
export function resolveSong(input,patternBytes,routes=defaultRoutes(),options={}){
    const song=decodeSong(input),r=routesOf(routes),out=empty(r);
    check(patternBytes instanceof Map,"pattern ID map required");check(song.rows.length,"empty song");
    const passes=int(options.passes??(song.loop?1:song.passes),1,127,"export passes");
    const budget={used:0,limit:int(options.maxNotes??500000,1,1000000,"export note budget")};
    const decoded=new Map();
    let ticks=0,notes=0;
    for(const row of song.rows){
        if(!decoded.has(row.pattern)){
            check(patternBytes.has(row.pattern),"missing pattern "+row.pattern);
            decoded.set(row.pattern,decodePattern(patternBytes.get(row.pattern)));
        }
        const p=decoded.get(row.pattern);
        ticks+=p.lengthTicks*row.repeat*passes;
        check(ticks<=0x0fffffff,"MIDI export exceeds tick budget");
        for(let t=0;t<4;t++)if(!r[t].mute){
            const tr=r[t].drum?0:int(r[t].transpose+row.transpose,-36,36,"effective transpose");
            for(const n of p.tracks[t])if(n.pitch+tr>=0&&n.pitch+tr<=127)notes+=row.repeat*passes;
        }
        check(notes<=budget.limit,"MIDI export exceeds note budget");
    }
    for(let pass=0;pass<passes;pass++)for(const row of song.rows)
        append(out,decoded.get(row.pattern),r,row.bpm||song.bpm,row.transpose,row.repeat,budget);
    return out;
}
export function exportPatternMidi(input,routes=defaultRoutes(),type=1){return encodeMidi(resolvePattern(input,routes),type);}
export function exportSongMidi(input,patterns,routes=defaultRoutes(),type=1,options={}){return encodeMidi(resolveSong(input,patterns,routes,options),type);}

/* GP1 canonical encoder: adaptive representation identical to C gp_encode.
 * Native playback capacity is 256 notes per track. Do not quantize here. */
export function encodePattern(p){
    check(p&&typeof p==="object","pattern required");
    const len=length(p.bars,p.beats,p.unit),bpm=int(p.bpm,20,300,"pattern BPM");
    check(typeof p.name==="string"&&/^[ -~]{1,16}$/.test(p.name),"pattern name");
    check(Array.isArray(p.tracks)&&p.tracks.length===4,"four tracks required");
    const h=new Uint8Array(36),payload=[];
    const put16=(a,o,v)=>{a[o]=v&255;a[o+1]=v>>8;};
    const varput=(a,v)=>{while(v>=128){a.push((v&127)|128);v>>=7;}a.push(v);};
    h.set([71,80,1,p.bars,p.beats,p.unit]);put16(h,6,bpm);
    for(let i=0;i<p.name.length;i++)h[8+i]=p.name.charCodeAt(i);
    for(let t=0;t<4;t++){
        const notes=p.tracks[t];check(Array.isArray(notes),"track notes");
        put16(h,24+2*t,int(notes.length,0,256,"track note count"));
        let prev=0;const fixed=[],delta=[];
        for(const n of notes){
            check(n&&typeof n==="object","note");
            const start=int(n.start,prev,len-1,"note start"),dur=int(n.dur,1,len-start,"duration");
            const pitch=int(n.pitch,0,127,"pitch"),vel=int(n.vel,1,127,"velocity");
            fixed.push(start&255,start>>8,dur&255,dur>>8,pitch,vel);
            varput(delta,start-prev);varput(delta,dur);delta.push(pitch,vel);prev=start;
        }
        if(delta.length<fixed.length){h[32]|=1<<t;payload.push(delta);}
        else payload.push(fixed);
    }
    const out=new Uint8Array(36+payload.reduce((n,a)=>n+a.length,0));out.set(h);
    let at=36;for(const a of payload){out.set(a,at);at+=a.length;}return out;
}
