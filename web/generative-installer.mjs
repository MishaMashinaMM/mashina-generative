/* SPDX-License-Identifier: GPL-3.0-only */
import {productOf,logicalImage,sha256hex,Package} from "./fm1pkg.js";
import {Updater,PORT_RE} from "./fm1ota.js";
import {makeInstallerProgress} from "./generative-installer-progress.mjs";
const $=id=>document.getElementById(id);
const PRODUCT="FM-1_940",FILE="firmware/mashina-generative-0.1-test.fwsc";
let busy=false;
const status=t=>$("status").textContent=t;
const log=t=>{$("log").textContent+=t+"\n";};
function state(){for(const id of ["install","resume"])$(id).disabled=busy||!$("confirm").checked;}
$("confirm").onchange=()=>{state();if(!busy)status($("confirm").checked?"Ready — select Verify and install or Resume.":"Waiting for confirmation.");};
async function run(resume){
    if(busy||!$("confirm").checked)return;busy=true;state();$("log").textContent="";
    const progress=makeInstallerProgress({status,log,progress:done=>{
        const bar=$("progress");bar.max=1;
        if(done)bar.value=1;else bar.removeAttribute("value");
    }});
    $("progress").value=0;
    try{
        status("Verifying package and manifest…");
        const response=await fetch(FILE,{cache:"no-store"}),manifest=await fetch("firmware/SHA256SUMS",{cache:"no-store"});
        if(!response.ok||!manifest.ok)throw Error("Missing firmware or manifest. Extract and serve the complete ZIP.");
        const bytes=new Uint8Array(await response.arrayBuffer()),sha=await sha256hex(bytes),expected=(await manifest.text()).trim().split(/\s+/)[0];
        if(sha!==expected||productOf(bytes)!==PRODUCT)throw Error("Package identity or hash mismatch");
        const p=new Package(bytes);if(p.product!==PRODUCT)throw Error("Unexpected package");
        const image=logicalImage(bytes);log("Verified "+PRODUCT+" SHA256 "+sha);
        if(!navigator.requestMIDIAccess)throw Error("Web MIDI unavailable. Use Chrome/Edge on localhost or HTTPS.");
        const access=await navigator.requestMIDIAccess({sysex:true});
        const ins=[...access.inputs.values()].filter(p=>p.state!=="disconnected"&&PORT_RE.test(p.name||""));
        const outs=[...access.outputs.values()].filter(p=>p.state!=="disconnected"&&PORT_RE.test(p.name||""));
        if(ins.length!==1||outs.length!==1)throw Error("Connect exactly one FM1-like MIDI input and output; disconnect other gear.");
        log("Input: "+ins[0].name+" / Output: "+outs[0].name);
        const updater=new Updater(access,log);
        const {step}=progress;
        if(resume){if(!await updater.resume(image,step,PRODUCT))throw Error("No resumable update completed. Keep this exact package for recovery.");}
        else await updater.install(image,PRODUCT,step);
        $("progress").max=1;$("progress").value=1;status("Firmware identity verified. Test sound before initializing storage.");
    }catch(e){progress.finish();$("progress").value=0;status("Stopped: "+e.message);log(e.stack||e.message);}
    finally{progress.finish();busy=false;state();}
}
$("install").onclick=()=>run(false);$("resume").onclick=()=>run(true);$("confirm").onchange();
