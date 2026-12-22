(() => {
"use strict";
const $=id=>document.getElementById(id),{api,send,notice,requireLogin}=window.WorkHub;
const id=Number(new URLSearchParams(location.search).get("file_id")||0);
let documentInfo=null;
const textTypes=new Set(["text/plain","text/csv","text/markdown"]);
const dateLabel=s=>{const v=new Date(String(s).replace(" ","T")+"Z");return Number.isNaN(v.getTime())?s:v.toLocaleString();};
function download(version,label){
  const link=document.createElement("a");link.className="file-download";
  link.href="/api/files/"+id+"?download=1"+(version===null?"":"&version="+version);
  link.download=documentInfo.filename;link.textContent=label;return link;
}
async function reload(){
  documentInfo=await api("/api/files/"+id+"/versions");
  const d=documentInfo;
  $("documentTitle").textContent=d.filename;
  $("documentInfo").textContent=d.can_edit?"Edit text or upload a revised copy. Earlier versions are preserved.":"This document is read-only for your account.";
  const textEdit=["text/plain","text/csv","text/markdown"].includes(d.mime);
  $("textEdit").hidden=!textEdit||!d.can_edit;
  $("fileEdit").hidden=textEdit||!d.can_edit||d.mime.startsWith("audio/")||d.mime.startsWith("video/")||d.mime.startsWith("image/");
  $("actions").replaceChildren(download(null,"Download latest"));
  const entries=$("versionList");entries.replaceChildren();
  for(const version of [...d.versions].reverse()){
    const card=document.createElement("div");card.className="document-version";
    const info=document.createElement("div");
    const title=document.createElement("strong");
    title.textContent=version.version_id===0?"Original":version.version_id===d.current_version_id?"Latest revision":"Previous revision";
    const description=document.createElement("p");description.className="small";
    description.textContent="Edited by "+version.editor+" · "+dateLabel(version.created_at);
    info.append(title,description);card.append(info,download(version.version_id,"Download"));
    entries.append(card);
  }
  if(textEdit){
    const response=await fetch("/api/files/"+id,{credentials:"same-origin",cache:"no-store"});
    if(!response.ok)throw new Error("Unable to load text file");
    $("textContent").value=await response.text();
  }
  const ext=d.filename.split(".").pop().toLowerCase();
  $("revisionFile").accept="."+ext+","+d.mime;
  $("documentStatus").textContent="Current revision "+d.versions.length;
}
function encode(blob){
  if(!blob.size||blob.size>5*1024*1024)throw Error("File must be 1 byte to 5 MB");
  return new Promise((resolve,reject)=>{
    const reader=new FileReader();reader.onerror=()=>reject(Error("File could not be read"));
    reader.onload=()=>resolve(String(reader.result).split(",")[1]);reader.readAsDataURL(blob);
  });
}
async function save(blob,button){
  button.disabled=true;notice("");$("documentStatus").textContent="Saving…";
  try{
    await send("/api/files/"+id+"/versions",{
      mime:documentInfo.mime,base_version_id:documentInfo.current_version_id,data:await encode(blob)
    });
    await reload();$("documentStatus").textContent="Revision saved. All permitted employees see the latest copy.";
  }catch(e){$("documentStatus").textContent="Could not save revision.";notice(e.message);}
  finally{button.disabled=false;}
}
$("saveText").onclick=()=>save(new Blob([$("textContent").value],{type:documentInfo.mime}),$("saveText"));
$("saveFile").onclick=()=>{
  const f=$("revisionFile").files[0];
  if(!f){notice("Choose a revised file");return;}
  const ext=name=>(name.split(".").pop()||"").toLowerCase();
  if(ext(f.name)!==ext(documentInfo.filename)){notice("The revised file must have the same extension as the original.");return;}
  save(f,$("saveFile"));
};
(async()=>{
  if(!Number.isSafeInteger(id)||id<1){notice("Choose a document from Files or Projects");return;}
  if(!await requireLogin())return;
  try{await reload();}catch(e){notice(e.message);}
})();
})();