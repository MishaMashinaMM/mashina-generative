/* SPDX-License-Identifier: GPL-3.0-only */
import {GenerativeLink} from "../generative/link.mjs";
import {describe,typeName,encodeBundle,decodeBundle,restoreBundle,decodeProject} from "../generative/bundle.mjs";
import {defaultRoutes,exportPatternMidi,exportSongMidi} from "../generative/wire.mjs";
import {readMidi,importPattern} from "../generative/midi_import.mjs";
const $=id=>document.getElementById(id);
let access,link,busy=false,records=[],selected=new Set(),source="offline",pendingMidi=null;
const key=r=>r.type+":"+r.id;
const status=s=>{$("status").textContent=s;};
const progress=(n,max)=>{$("progress").max=max||1;$("progress").value=n;};
function buttonState(){
    for(const id of ["ports","connect","disconnect","refresh","open","restore","export","backup","midiExport","inspect","midImport","midBundle"])$(id).disabled=busy;
    if(!busy){
        $("connect").disabled=!access||!$("input").value||!$("output").value;
        $("disconnect").disabled=!link;$("refresh").disabled=!link;$("restore").disabled=!link;
        $("midImport").disabled=!link||!pendingMidi;$("midBundle").disabled=!pendingMidi;
        $("backup").disabled=!records.length;$("export").disabled=!selected.size;
        $("midiExport").disabled=records.filter(r=>selected.has(key(r))&&(r.type===1||r.type===2)).length!==1;
    }
}
async function task(fn){
    if(busy)return;busy=true;buttonState();progress(0,1);
    try{await fn();}catch(e){status(e.message+(e.completed?"\nAcknowledged restored objects: "+e.completed.size:""));}finally{busy=false;buttonState();}
}
function option(select,value,label){const o=document.createElement("option");o.value=String(value);o.textContent=label;select.append(o);}
function ports(){
    for(const [id,list] of [["input",access.inputs],["output",access.outputs]]){
        const el=$(id),prev=el.value;el.replaceChildren();
        for(const p of list.values())if(p.state==="connected")option(el,p.id,p.name||p.id);
        if([...el.options].some(o=>o.value===prev))el.value=prev;
        else{const match=[...el.options].find(o=>/MASHINA GENERATIVE|FM-1/i.test(o.textContent));if(match)el.value=match.value;}
    }buttonState();
}
function visible(){const t=Number($("filter").value);return records.filter(r=>!t||r.type===t);}
function render(){
    const body=$("objects");body.replaceChildren();
    for(const r of visible()){
        const tr=document.createElement("tr"),td=document.createElement("td"),cb=document.createElement("input");
        cb.type="checkbox";cb.checked=selected.has(key(r));cb.setAttribute("aria-label","Select "+typeName(r.type)+" "+r.id);
        cb.onchange=()=>{if(cb.checked)selected.add(key(r));else selected.delete(key(r));summary();buttonState();};
        td.append(cb);tr.append(td);
        const d=describe(r.type,r.bytes);
        for(const [text,cls] of [[typeName(r.type)+" "+r.id,""],[d.name,""],[d.detail,"detail"],[String(r.bytes.length),""]]){
            const cell=document.createElement("td");cell.textContent=text;cell.className=cls;tr.append(cell);
        }body.append(tr);
    }
    const el=$("routes"),prev=el.value;el.replaceChildren();option(el,0,"Default 1 / 2 / 3 / 10 (T4 drums)");
    for(const r of records.filter(r=>r.type===5))option(el,r.id,describe(r.type,r.bytes).name+" (#"+r.id+")");
    if([...el.options].some(o=>o.value===prev))el.value=prev;
    summary();buttonState();
}
function summary(){$("summary").textContent=records.length+" objects · "+selected.size+" selected · "+source;}
async function refresh(){
    status("Reading database index…");const info=await link.info(),index=[];
    for(let type=1;type<=5;type++)index.push(...await link.list(type,info.generation));
    const next=[];let done=0,total=index.reduce((n,r)=>n+r.size,0);
    for(const item of index){
        const b=await link.read(item,info.generation,(n)=>{progress(done+n,total);status("Reading "+typeName(item.type)+" "+item.id);});
        describe(item.type,b);next.push({...item,bytes:b});done+=b.length;
    }
    const end=await link.info();if(end.generation!==info.generation)throw new Error("Database changed during refresh. Retry.");
    records=next;selected.clear();source="FM1 snapshot";$("capacity").textContent=info.free.toLocaleString()+" bytes free in musical database";
    render();status("Connected · "+records.length+" stored objects read.");progress(1,1);
}
function download(name,bytes,mime){
    const url=URL.createObjectURL(new Blob([bytes],{type:mime})),a=document.createElement("a");a.href=url;a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),1000);
}
const saveBundle=(name,items)=>download(name+".generative",encodeBundle(records,items),"application/json");
const file=async id=>{const f=$(id).files[0];if(!f)throw new Error("Choose a file first.");if(f.size>8*1024*1024)throw new Error("File too large.");return f;};
$("ports").onclick=()=>task(async()=>{
    if(!navigator.requestMIDIAccess)throw new Error("Web MIDI is unavailable. Use a supported Chromium browser over HTTPS.");
    access=await navigator.requestMIDIAccess({sysex:true});access.onstatechange=ports;ports();status("Select matching FM1 MIDI input and output.");
});
$("input").onchange=$("output").onchange=buttonState;
$("connect").onclick=()=>task(async()=>{
    link?.close();link=null;
    const input=access.inputs.get($("input").value),output=access.outputs.get($("output").value);
    await input.open();await output.open();link=new GenerativeLink(input,output);
    try{await refresh();}catch(e){link.close();link=null;throw e;}
});
$("disconnect").onclick=()=>task(async()=>{link?.close();link=null;status("Disconnected. Cached library remains available offline.");source="cached snapshot";summary();});
$("refresh").onclick=()=>task(refresh);
$("filter").onchange=render;
$("all").onclick=()=>{for(const r of visible())selected.add(key(r));render();};
$("none").onclick=()=>{selected.clear();render();};
$("export").onclick=()=>task(async()=>{saveBundle("generative-selection",records.filter(r=>selected.has(key(r))));status("Selection and all required dependencies exported.");});
$("backup").onclick=()=>task(async()=>{if(link)await refresh();saveBundle("generative-backup",records);status("Stored library backup exported.");});
$("open").onclick=()=>task(async()=>{records=decodeBundle(await (await file("bundle")).text());selected.clear();source="offline bundle";$("capacity").textContent="";render();status("Bundle validated. No device changes.");});
$("restore").onclick=()=>task(async()=>{
    const r=decodeBundle(await (await file("bundle")).text());if(!confirm("Add "+r.length+" objects to FM1? Existing objects will remain. This batch is not atomic."))return;
    await restoreBundle(link,r,({index,total,record,n,max})=>{progress(index,total);status("Restoring "+typeName(record.type)+" "+record.id+" · "+n+"/"+max+" bytes · "+index+"/"+total+" objects");});
    await refresh();status("Restore complete. All references remapped to new IDs.");
});
$("midiExport").onclick=()=>task(async()=>{
    const r=records.filter(r=>selected.has(key(r))&&(r.type===1||r.type===2));
    if(r.length!==1)throw new Error("Select exactly one pattern or song.");
    const p=records.find(r=>r.type===5&&r.id===Number($("routes").value));
    const routes=p?decodeProject(p.bytes).routes:defaultRoutes();
    if(!p&&!confirm("Export with default routing? This may not match the original project."))return;
    const type=Number($("midtype").value),patterns=new Map(records.filter(x=>x.type===1).map(x=>[x.id,x.bytes]));
    const opts=$("passes").value?{passes:Number($("passes").value)}:{};
    const b=r[0].type===1?exportPatternMidi(r[0].bytes,routes,type):exportSongMidi(r[0].bytes,patterns,routes,type,opts);
    download(describe(r[0].type,r[0].bytes).name.replace(/[^a-z0-9_-]/gi,"_")+".mid",b,"audio/midi");
    status("Static MIDI exported using "+(p?describe(5,p.bytes).name:"default routing")+".");
});
$("midfile").onchange=()=>{pendingMidi=null;$("mapping").replaceChildren();buttonState();};
$("inspect").onclick=()=>task(async()=>{
    const f=await file("midfile"),bytes=new Uint8Array(await f.arrayBuffer()),m=readMidi(bytes);
    pendingMidi={bytes,m,name:f.name.replace(/\.[^.]+$/,"").replace(/[^ -~]/g,"_").slice(0,16)||"MIDI import",map:new Map()};
    const area=$("mapping");area.replaceChildren();
    for(let i=0;i<m.groups.length;i++){
        const g=m.groups[i],row=document.createElement("p"),label=document.createElement("label"),s=document.createElement("select");
        label.textContent="Source "+g.track+" / CH "+g.channel+" · "+g.notes.length+" notes "+(g.name||"")+" ";
        option(s,"-1","Omit");for(let t=0;t<4;t++)option(s,t,"Track "+(t+1));s.value=i<4?String(i):"-1";
        label.append(s);row.append(label);area.append(row);pendingMidi.map.set(g.id,s);
    }
    const warn=document.createElement("p");warn.className="muted";warn.textContent=m.warnings.join(" ");area.append(warn);
    status("MIDI inspected. Review source mapping and any warnings before importing.");
});
function midiPrepared(){
    if(!pendingMidi)throw new Error("Inspect the MIDI first.");
    const mapping=Object.fromEntries([...pendingMidi.map].map(([k,s])=>[k,s.value==="-1"?null:Number(s.value)]));
    return importPattern(pendingMidi.bytes,{name:pendingMidi.name,mapping,allowRounding:$("round").checked,allowLossy:$("lossy").checked});
}
function acceptMidi(r){return !r.warnings.length||confirm(r.warnings.join("\n")+"\nContinue?");}
$("midImport").onclick=()=>task(async()=>{const r=midiPrepared();if(!acceptMidi(r))return;const id=await link.upload(1,r.bytes,progress);await refresh();status("MIDI imported as pattern "+id+". Assign the desired sounds and MIDI channels on FM1.");});
$("midBundle").onclick=()=>task(async()=>{const r=midiPrepared();if(!acceptMidi(r))return;download(pendingMidi.name+".generative",encodeBundle([{type:1,id:1,bytes:r.bytes}]),"application/json");status("MIDI pattern bundle exported.");});
render();
