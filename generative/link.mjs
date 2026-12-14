/* SPDX-License-Identifier: GPL-3.0-only */
export const CHUNK=96;
export const CMD=Object.freeze({INFO:1,NEXT:2,READ:3,BEGIN:4,DATA:5,COMMIT:6,ABORT:7});
const check=(ok,msg)=>{if(!ok)throw new Error(msg);};
export function crc32(b){let c=0xffffffff;for(const x of b){c^=x;for(let j=0;j<8;j++)c=(c>>>1)^((-(c&1))&0xedb88320);}return (~c)>>>0;}
const u16=(v)=>[v&255,(v>>>8)&255],u32=(v)=>[...u16(v),...u16(v>>>16)];
const rd16=(b,o)=>b[o]+256*b[o+1],rd32=(b,o)=>(rd16(b,o)+65536*rd16(b,o+2))>>>0;
export function frame(cmd,seq,body=[]){
    const raw=Uint8Array.from([1,cmd,...u16(seq),...body]);
    check(raw.length<=124,"Frame too large");
    const result=[0xf0,0x7d,0x47,0x4e];
    for(const x of [...raw,...u32(crc32(raw))])result.push(x&15,x>>>4);
    result.push(0xf7);return Uint8Array.from(result);
}
export function parseFrame(input){
    const b=Uint8Array.from(input);
    check(b.length>=21&&b.length<=261&&b[0]===240&&b[1]===125&&b[2]===71&&b[3]===78&&b.at(-1)===247&&(b.length-5)%2===0,"Not GN1");
    const raw=new Uint8Array((b.length-5)/2);
    for(let i=0;i<raw.length;i++){const lo=b[4+2*i],hi=b[5+2*i];check(lo<16&&hi<16,"Invalid nibble");raw[i]=lo|(hi<<4);}
    const data=raw.subarray(0,-4);check(data[0]===1&&rd32(raw,raw.length-4)===crc32(data),"Invalid GN1 CRC/version");
    return {cmd:data[1],seq:rd16(data,2),body:data.slice(4)};
}
export class GenerativeLink {
    constructor(input,output,{timeout=5000}={}){
        this.input=input;this.output=output;this.timeout=timeout;this.seq=0;this.pending=null;
        this.receive=e=>{let r;try{r=parseFrame(e.data);}catch{return;}
            const p=this.pending;if(!p||r.seq!==p.seq||r.cmd!==(p.cmd|128)||!r.body.length)return;
            this.pending=null;clearTimeout(p.timer);
            const status=r.body[0]>=128?r.body[0]-256:r.body[0];
            if(status)p.reject(Object.assign(new Error("Device status "+status),{status}));else p.resolve(r.body.slice(1));
        };
        input.addEventListener("midimessage",this.receive);
    }
    close(){this.input.removeEventListener("midimessage",this.receive);if(this.pending){clearTimeout(this.pending.timer);this.pending.reject(new Error("Closed"));this.pending=null;}}
    request(cmd,body=[],timeout=this.timeout){
        check(!this.pending,"Request already pending");const seq=this.seq=(this.seq+1)&65535;
        return new Promise((resolve,reject)=>{
            const timer=setTimeout(()=>{this.pending=null;reject(new Error("Device response timed out"));},timeout);
            this.pending={cmd,seq,timer,resolve,reject};
            try{this.output.send(frame(cmd,seq,body));}catch(e){clearTimeout(timer);this.pending=null;reject(e);}
        });
    }
    async info(){
        const b=await this.request(CMD.INFO,[],15000);check(b.length===18,"Bad INFO");
        return {generation:rd32(b,0),free:rd32(b,4),counts:Array.from({length:5},(_,i)=>rd16(b,8+2*i))};
    }
    async list(type,generation){
        const items=[];let after=0;
        while(true){const b=await this.request(CMD.NEXT,[type,...u16(after),...u32(generation)]);
            check(b.length===4,"Bad NEXT");const id=rd16(b,0),size=rd16(b,2);
            if(!id)return items;check(id>after&&size>0&&size<=8220,"Invalid record");items.push({type,id,size});after=id;}
    }
    async read(item,generation,onProgress=()=>{}){
        check(item.size>0&&item.size<=8220,"Bad object size");const out=new Uint8Array(item.size);
        for(let at=0;at<out.length;at+=CHUNK){const n=Math.min(CHUNK,out.length-at),b=await this.request(CMD.READ,[item.type,...u16(item.id),...u16(at),n,...u32(generation)]);
            check(b.length===n,"Bad read length");out.set(b,at);onProgress(at+n,out.length);}
        return out;
    }
    async upload(type,bytes,onProgress=()=>{}){
        check(bytes instanceof Uint8Array&&bytes.length>0&&bytes.length<=8220,"Invalid object");
        let token=crypto.getRandomValues(new Uint32Array(1))[0]||1;
        const key=u32(token);let committed=false;
        try{
            let b=await this.request(CMD.BEGIN,[type,...u16(bytes.length),...key,...u32(crc32(bytes))]);
            check(b.length===2&&rd16(b,0)===0,"Bad BEGIN");
            for(let at=0;at<bytes.length;at+=CHUNK){
                const part=bytes.subarray(at,at+CHUNK);
                b=await this.request(CMD.DATA,[...key,...u16(at),...part]);
                check(b.length===2&&rd16(b,0)===at+part.length,"Bad DATA acknowledgement");onProgress(at+part.length,bytes.length);
            }
            // Do not retry automatically across resets: a lost COMMIT response
            // can mean the record was saved. Refresh the list before retrying.
            committed=true;b=await this.request(CMD.COMMIT,key,30000);
            check(b.length===2&&rd16(b,0)>0,"Bad COMMIT");return rd16(b,0);
        }catch(e){
            if(!committed){try{await this.request(CMD.ABORT,key);}catch{}}
            else e.message+="; verify the object list before retrying";
            throw e;
        }
    }
}
