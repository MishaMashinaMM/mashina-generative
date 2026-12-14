/* SPDX-License-Identifier: GPL-3.0-only
 * Static Standard MIDI File encoder; no synthesis, realtime randomness or Web MIDI.
 * Input is the resolved composition timeline, with all timing in 480 PPQN ticks.
 * Browser and Node compatible. No external dependencies.
 */
export const PPQN=480;
const MAX_DELTA=0x0fffffff;
function check(ok,msg){if(!ok)throw new RangeError(msg);}
function int(x,min,max,label){check(Number.isInteger(x)&&x>=min&&x<=max,label);return x;}
function be(n,bytes){return Array.from({length:bytes},(_,i)=>Math.floor(n/2**(8*(bytes-i-1)))&255);}
function vlq(n){
    int(n,0,MAX_DELTA,"MIDI delta outside VLQ range");
    const a=[n&127];while(n>=128){n=Math.floor(n/128);a.unshift((n&127)|128);}return a;
}
function meta(type,data){return [255,type,...vlq(data.length),...data];}
function utf8(s){return Array.from(new TextEncoder().encode(s));}
function chunk(id,body){
    int(body.length,0,0xffffffff,"MIDI chunk too large");
    const out=new Uint8Array(8+body.length);out.set(utf8(id));out.set(be(body.length,4),4);out.set(body,8);return out;
}
function concat(parts){
    const n=parts.reduce((s,a)=>s+a.length,0),out=new Uint8Array(n);let at=0;
    for(const p of parts){out.set(p,at);at+=p.length;}return out;
}
function encodeTrack(events,end){
    // At a shared timestamp, metadata then note-offs then note-ons.
    events.sort((a,b)=>a.at-b.at||a.order-b.order||a.index-b.index);
    const bytes=[];let prev=0;
    for(const e of events){bytes.push(...vlq(e.at-prev),...e.bytes);prev=e.at;}
    bytes.push(...vlq(end-prev),255,47,0);
    return chunk("MTrk",Uint8Array.from(bytes));
}
function timeline(events,label,end,validate,encode){
    check(Array.isArray(events)&&events.length>0,label+" timeline required");
    let prev=-1;
    return events.map((e,i)=>{
        check(e&&typeof e==="object",label+" event");
        const at=int(e.at,0,end-1,label+" tick");
        check(at>prev&&(i!==0||at===0),label+" timeline must start at zero and increase");
        prev=at;validate(e);
        return {at,order:0,index:i,bytes:encode(e)};
    });
}
/*
 * composition = { lengthTicks, bpm?, meter?: [numerator,denominator],
 *   tempos?: [{at,bpm}], meters?: [{at,beats,unit}], tracks:
 *   [{name,channel:1..16,notes:[{start,dur,pitch,vel}]}] }
 * All start/duration and arrangement/transpose/mute choices must already be resolved.
 * Type 1: conductor plus 1–4 musical tracks; Type 0: one combined track.
 * Every output track ends at lengthTicks, including trailing rests.
 * Overlapping same-channel/pitch ownership is rejected rather than silently altered.
 */
export function encodeMidi(composition,type=1){
    check(composition&&typeof composition==="object","composition required");
    int(type,0,1,"MIDI type");
    const end=int(composition.lengthTicks,1,MAX_DELTA,"composition length");
    const tracks=composition.tracks;
    check(Array.isArray(tracks)&&tracks.length>=1&&tracks.length<=4,"one to four tracks required");
    const tempos=composition.tempos??[{at:0,bpm:composition.bpm??120}];
    const meter=composition.meter??[4,4];
    const meters=composition.meters??[{at:0,beats:meter[0],unit:meter[1]}];
    const te=timeline(tempos,"tempo",end,e=>int(e.bpm,20,300,"BPM"),
        e=>meta(81,be(Math.round(60000000/e.bpm),3)));
    const me=timeline(meters,"meter",end,e=>{
        int(e.beats,1,32,"meter numerator");check([1,2,4,8,16,32].includes(e.unit),"meter denominator");
    },e=>meta(88,[e.beats,Math.log2(e.unit),24,8]));
    const conductor=[...te,...me],all=[],groups=[],ownership=new Map();let index=0;
    for(const t of tracks){
        check(t&&typeof t==="object","track required");
        const channel=int(t.channel,1,16,"MIDI channel")-1;
        check(Array.isArray(t.notes),"track notes required");
        const events=[];
        const name=t.name??"";
        check(typeof name==="string"&&name.length<=128,"track name");
        if(name)events.push({at:0,order:0,index:index++,bytes:meta(3,utf8(name))});
        for(const n of t.notes){
            check(n&&typeof n==="object","note required");
            const start=int(n.start,0,end-1,"note start");
            const dur=int(n.dur,1,end-start,"note duration");
            const pitch=int(n.pitch,0,127,"note pitch"),vel=int(n.vel,1,127,"note velocity");
            const key=channel*128+pitch;
            if(!ownership.has(key))ownership.set(key,[]);
            ownership.get(key).push([start,start+dur]);
            events.push({at:start,order:2,index:index++,bytes:[144|channel,pitch,vel]});
            events.push({at:start+dur,order:1,index:index++,bytes:[128|channel,pitch,0]});
        }
        groups.push(events);for(const e of events)if(e.order!==0)all.push(e);
    }
    for(const spans of ownership.values()){
        spans.sort((a,b)=>a[0]-b[0]||a[1]-b[1]);
        let until=-1;for(const [start,stop] of spans){check(start>=until,"overlapping notes share a MIDI channel and pitch");until=stop;}
    }
    const chunks=type===0?[encodeTrack([...conductor,...all],end)]:
        [encodeTrack(conductor,end),...groups.map(g=>encodeTrack(g,end))];
    return concat([chunk("MThd",Uint8Array.from([...be(type,2),...be(chunks.length,2),...be(PPQN,2)])),...chunks]);
}
