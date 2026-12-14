/* SPDX-License-Identifier: GPL-3.0-only
 * Standard MIDI File Type 0/1 -> native GP1 pattern.
 * Strict bounds; no implicit quantization, discarded notes or tempo flattening.
 * Source groups are track/channel pairs, so Type 1 preserves track separation.
 */
import {PPQN} from "./midi.mjs";
import {encodePattern} from "./wire.mjs";
function check(ok,msg){if(!ok)throw new RangeError(msg);}
function int(n,a,b,label){check(Number.isInteger(n)&&n>=a&&n<=b,label);return n;}
export function readMidi(input){
    check(input instanceof Uint8Array&&input.length>=14&&input.length<=8*1024*1024,"MIDI file size");
    const b=input,view=new DataView(b.buffer,b.byteOffset,b.byteLength);
    let at=0,end=b.length;
    function take(n){check(Number.isInteger(n)&&n>=0&&n<=end-at,"truncated MIDI");const p=at;at+=n;return p;}
    function byte(){return b[take(1)];}
    function word(){return view.getUint16(take(2));}
    function long(){return view.getUint32(take(4));}
    function tag(s){for(const c of s)check(byte()===c.charCodeAt(0),"expected "+s);}
    function vlq(){let v=0;for(let i=0;i<4;i++){const x=byte();v=v*128+(x&127);if(!(x&128))return v;}throw new RangeError("invalid MIDI VLQ");}
    function data(){return int(byte(),0,127,"invalid MIDI data byte");}
    tag("MThd");const head=long();check(head>=6&&head<=end-at,"MIDI header size");
    const format=word(),tracks=word(),division=word();
    check(format===0||format===1,"only MIDI Type 0 and Type 1 supported");
    int(tracks,1,128,"MIDI track count");check(format!==0||tracks===1,"Type 0 must contain one track");
    int(division,1,32767,"SMPTE/invalid MIDI division unsupported");take(head-6);
    const groups=[],tempos=[],meters=[],warnings=new Set();
    let lastTick=0,totalEvents=0,totalNotes=0;
    for(let t=0;t<tracks;t++){
        end=b.length;tag("MTrk");const n=long();check(n<=end-at,"truncated MTrk");
        end=at+n;let tick=0,running=0,done=false,title="";
        const channels=new Map(),active=new Map();
        while(at<end){
            check(++totalEvents<=500000,"MIDI event budget exceeded");
            tick+=vlq();check(tick<=0x0fffffff,"MIDI tick budget exceeded");
            let st=byte();
            if(st<128){check(running>=128&&running<240,"missing running status");at--;st=running;}
            else running=st<240?st:0;
            if(st===255){
                const type=byte(),size=vlq(),p=take(size);
                if(type===47){check(size===0&&at===end,"invalid end of track");done=true;break;}
                if(type===81){
                    check(size===3,"invalid tempo meta");const us=b[p]*65536+b[p+1]*256+b[p+2];check(us>0,"zero tempo");tempos.push({tick,us});
                }else if(type===88){
                    check(size===4&&b[p]>0&&b[p+1]<=7,"invalid time signature");meters.push({tick,beats:b[p],unit:2**b[p+1]});
                }else if(type===3){title=new TextDecoder().decode(b.subarray(p,p+Math.min(size,128)));}
                else if(type===0x54||type===0x21||type===0x20||type===0x59||type===0x7f)warnings.add("Additional MIDI metadata is not stored.");
                continue;
            }
            if(st===240||st===247){take(vlq());warnings.add("SysEx messages are not stored.");continue;}
            check(st>=128&&st<240,"unsupported MIDI system event");
            const kind=st&240,channel=(st&15)+1,a=data(),v=(kind===192||kind===208)?0:data();
            if(kind===144||kind===128){
                const key=channel*128+a;
                if(kind===144&&v){
                    check(!active.has(key),"overlapping same-channel/pitch notes in source track");
                    active.set(key,{start:tick,pitch:a,vel:v});
                }else{
                    const on=active.get(key);check(on&&tick>on.start,"unmatched or zero-duration MIDI note");active.delete(key);
                    if(!channels.has(channel))channels.set(channel,[]);
                    check(++totalNotes<=100000,"MIDI note budget exceeded");
                    channels.get(channel).push({...on,dur:tick-on.start});
                }
            }else if(kind===176)warnings.add("Controller events (including sustain) are not stored.");
            else if(kind===224||kind===160||kind===208)warnings.add("Pitch bend and aftertouch are not stored.");
            else if(kind===192)warnings.add("Program changes are not stored; select sounds separately.");
        }
        check(done&&!active.size,"missing end-of-track or hanging notes");
        lastTick=Math.max(lastTick,tick);
        for(const [channel,notes] of [...channels].sort((a,b)=>a[0]-b[0])){
            notes.sort((a,b)=>a.start-b.start||a.pitch-b.pitch);
            groups.push({id:t+":"+channel,track:t+1,channel,name:title,notes});
        }
    }
    check(at===b.length,"trailing MIDI data");
    return {format,division,lastTick,groups,tempos,meters,warnings:[...warnings]};
}
/* A single GP1 has a fixed tempo and meter. Changes inside a song are
 * intentionally rejected here; multi-pattern song import is a later stage.
 * Explicit mapping can select/merge groups: object {sourceId: 0..3|null}.
 * Unmapped groups are errors. null means deliberately omit that group.
 * Non-representable PPQN positions and noninteger BPM require explicit
 * allowRounding. Unsupported expression requires allowLossy. */
export function importPattern(input,options={}){
    const m=readMidi(input),warnings=[...m.warnings];
    check(options.allowLossy||!warnings.length,"MIDI contains unsupported data: "+warnings.join(" "));
    const tempo=m.tempos.filter(e=>e.tick===0);
    const us=tempo[0]?.us??500000;
    check(m.tempos.every(e=>e.us===us),"tempo changes require song import");
    const exactBpm=60000000/us,bpm=Math.round(exactBpm);
    int(bpm,20,300,"tempo outside pattern range");
    if(Math.abs(exactBpm-bpm)>0.001){
        check(options.allowRounding,"fractional BPM requires explicit rounding");
        warnings.push("Tempo rounded to "+bpm+" BPM.");
    }
    const initial=m.meters.find(e=>e.tick===0)??{beats:4,unit:4};
    check(m.meters.every(e=>e.beats===initial.beats&&e.unit===initial.unit),"meter changes require song import");
    const {beats,unit}=initial;int(beats,1,12,"meter numerator");check(unit===4||unit===8,"unsupported pattern denominator");
    let rounded=false;
    function ticks(x){
        const n=x*PPQN/m.division;
        if(!Number.isInteger(n)){check(options.allowRounding,"MIDI timing not exactly representable at 480 PPQN");rounded=true;}
        return Math.round(n);
    }
    const mapping=options.mapping;
    check(mapping===undefined||mapping&&typeof mapping==="object"&&!Array.isArray(mapping),"mapping required");
    check(mapping!==undefined||m.groups.length<=4,"more than four source groups: explicit mapping required");
    if(mapping!==undefined)for(const k of Object.keys(mapping))check(m.groups.some(g=>g.id===k),"unknown source group "+k);
    const tracks=[[],[],[],[]],sourceChannels=[[],[],[],[]];
    for(let i=0;i<m.groups.length;i++){
        const g=m.groups[i];
        check(mapping===undefined||Object.hasOwn(mapping,g.id),"unmapped source group "+g.id);
        const t=mapping===undefined?i:mapping[g.id];
        if(t===null){warnings.push("Omitted source group "+g.id+" by selection.");continue;}
        int(t,0,3,"destination track");
        if(!sourceChannels[t].includes(g.channel))sourceChannels[t].push(g.channel);
        check(tracks[t].length+g.notes.length<=256,"native 256-note track capacity exceeded");
        for(const n of g.notes){
            const start=ticks(n.start),stop=ticks(n.start+n.dur);
            check(stop>start,"note collapsed by rounding");tracks[t].push({start,dur:stop-start,pitch:n.pitch,vel:n.vel});
        }
    }
    let last=ticks(m.lastTick);
    for(const a of tracks){
        a.sort((x,y)=>x.start-y.start||x.pitch-y.pitch);
        const until=new Int32Array(128);
        for(const n of a){check(n.start>=until[n.pitch],"mapped notes overlap on the same destination pitch");until[n.pitch]=n.start+n.dur;last=Math.max(last,until[n.pitch]);}
    }
    if(rounded)warnings.push("MIDI positions rounded to the nearest 480-PPQN tick.");
    const barTicks=beats*PPQN*4/unit,bars=Math.max(1,Math.ceil(last/barTicks));
    int(bars,1,32,"MIDI exceeds 32 pattern bars");check(bars*barTicks<=65535,"MIDI exceeds native tick length");
    if(bars*barTicks>last)warnings.push("Added "+(bars*barTicks-last)+" ticks of trailing rest to complete a bar.");
    const name=options.name??"MIDI import";
    const pattern={name,bpm,bars,beats,unit,tracks,lengthTicks:bars*barTicks};
    return {pattern,bytes:encodePattern(pattern),sourceChannels,warnings};
}
