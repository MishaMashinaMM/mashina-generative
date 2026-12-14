/* SPDX-License-Identifier: GPL-3.0-only */
/* M-UPGRADE progress values are request counts, not bytes written.
 * Update the live status for each request, log each stage once, and
 * summarize its final count before the next stage or after an error.
 */
export function makeInstallerProgress({status,log,progress}){
    const labels={start:"Starting update",verify:"Verifying package",loader:"Waiting for update loader",write:"Writing firmware",reboot:"Restarting FM1",done:"Firmware identity verified"};
    let phase=null,count=null;
    const finish=()=>{
        if(count!==null){log((labels[phase]||phase)+": "+count+" requests served");count=null;}
    };
    const step=(name,value)=>{
        const label=labels[name]||name;
        if(phase!==name){
            finish();phase=name;
            log(label+(typeof value==="string"?" · "+value:""));
        }
        if((name==="verify"||name==="write")&&Number.isFinite(value)){
            count=value;status(label+" · "+value+" requests served");
        }else status(label+(value===undefined?"":" · "+value));
        progress(name==="done");
    };
    return {step,finish};
}
