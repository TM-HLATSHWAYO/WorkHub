(() => {
"use strict";
const page = document.body.dataset.page;
const $ = id => document.getElementById(id);
const notice = msg => { const el = $("notice"); if (el) { el.hidden = !msg; el.textContent = msg || ""; } };
async function api(path, opts={}) {
  const response = await fetch(path, {
    credentials: "same-origin",
    ...opts,
    headers: { "X-WorkHub-Request": "1", ...(opts.body ? { "Content-Type": "application/json" } : {}), ...(opts.headers || {}) }
  });
  const contentType = response.headers.get("Content-Type") || "";
  const data = contentType.includes("json") ? await response.json() : null;
  if (!response.ok) throw new Error(data?.error || "Request failed: " + response.status);
  return data;
}
const send = (path, body) => api(path, { method: "POST", body: JSON.stringify(body) });
const output = (node, text, tag="p") => { const e=document.createElement(tag);e.textContent=text;node.appendChild(e);return e; };
const button = (container,text,action) => {const b=document.createElement("button");b.className="selection";b.textContent=text;b.addEventListener("click",action);container.appendChild(b);return b;};
const downloadLink = (id,name) => {
  const a=document.createElement("a");
  a.href="/api/files/"+encodeURIComponent(id)+"?download=1";
  a.textContent="Download";
  a.className="file-download";
  a.setAttribute("download",name||"attachment");
  return a;
};
let activePreviewUrl=null;
function closePreview() {
  const preview=$("filePreview");
  if(preview) {
    preview.hidden=true;
    const content=$("previewContent");
    if(content)content.replaceChildren();
  }
  if(activePreviewUrl){URL.revokeObjectURL(activePreviewUrl);activePreviewUrl=null;}
}
function previewSupported(mime) {
  return /^(application\/pdf|text\/plain|image\/(png|jpeg|webp)|audio\/(webm|ogg|mp4)|video\/(webm|mp4))$/.test(mime||"");
}
async function openPreview(id,name,mime) {
  closePreview();
  const modal=$("filePreview"), body=$("previewContent");
  if(!modal||!body) return;
  $("previewTitle").textContent=name||"Attachment";
  $("previewDownload").href="/api/files/"+encodeURIComponent(id)+"?download=1";
  $("previewDownload").setAttribute("download",name||"attachment");
  modal.hidden=false;
  const status=document.createElement("p");
  status.textContent="Opening attachment…";body.appendChild(status);
  try {
    if(!previewSupported(mime))throw new Error("Preview unavailable for this file format. Use Download.");
    const response=await fetch("/api/files/"+encodeURIComponent(id),{credentials:"same-origin",cache:"no-store"});
    if(!response.ok)throw new Error(response.status===401?"Please sign in again.":"Could not open this file.");
    const data=await response.blob();
    if(modal.hidden)return;
    body.replaceChildren();
    if(mime==="text/plain") {
      const text=await data.text();
      const pre=document.createElement("pre");pre.className="file-text";
      pre.textContent=text;body.appendChild(pre);
    } else {
      activePreviewUrl=URL.createObjectURL(data);
      let viewer;
      if(mime==="application/pdf"){
        viewer=document.createElement("iframe");viewer.className="file-pdf";
        viewer.title="PDF document preview";viewer.src=activePreviewUrl;
      }else if(mime.startsWith("image/")){
        viewer=document.createElement("img");viewer.className="file-image";
        viewer.alt=name||"Shared image";viewer.src=activePreviewUrl;
      }else if(mime.startsWith("audio/")){
        viewer=document.createElement("audio");viewer.controls=true;
        viewer.preload="metadata";viewer.src=activePreviewUrl;
      }else if(mime.startsWith("video/")){
        viewer=document.createElement("video");viewer.controls=true;viewer.playsInline=true;
        viewer.preload="metadata";viewer.src=activePreviewUrl;
      }
      if(viewer)body.appendChild(viewer);
    }
  }catch(e){body.replaceChildren();const p=document.createElement("p");p.textContent=e.message;body.appendChild(p);}
}
function attachmentControls(id,name,mime){
  const bar=document.createElement("div");bar.className="file-actions";
  const title=document.createElement("span");title.textContent=name||"Attachment";
  bar.appendChild(title);
  if(previewSupported(mime)){
    const preview=document.createElement("button");
    preview.type="button";preview.textContent=mime.startsWith("audio/")?"Listen":mime.startsWith("video/")?"Watch":"View";
    preview.onclick=()=>openPreview(id,name,mime);
    bar.appendChild(preview);
  }
  const revisable=new Set(["text/plain","text/csv","text/markdown","application/pdf",
    "application/msword","application/vnd.ms-excel","application/vnd.ms-powerpoint",
    "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    "application/vnd.openxmlformats-officedocument.presentationml.presentation",
    "application/vnd.oasis.opendocument.text","application/vnd.oasis.opendocument.spreadsheet",
    "application/rtf","text/rtf"]);
  if(revisable.has(mime)){
    const edit=document.createElement("a");edit.className="file-download";
    edit.href="/documents?file_id="+encodeURIComponent(id);
    edit.textContent="Edit / versions";bar.appendChild(edit);
  }
  bar.appendChild(downloadLink(id,name));
  return bar;
}
$("closePreview")?.addEventListener("click",closePreview);
$("filePreview")?.addEventListener("click",e=>{if(e.target===$("filePreview"))closePreview();});
window.addEventListener("keydown",e=>{if(e.key==="Escape")closePreview();});
window.addEventListener("pagehide",closePreview);
let currentUser=null;
async function requireLogin() {
  try { currentUser=await api("/api/me");return currentUser; }
  catch { location.href="/login";return null; }
}
$("logout")?.addEventListener("click",async () => {try {await api("/api/auth/logout",{method:"POST"});}finally{location.href="/login";}});
const authForm = page==="register" ? $("registerForm") : page==="login" ? $("loginForm") : null;
if (authForm) authForm.addEventListener("submit", async e => {
  e.preventDefault();notice("");
  const fields=Object.fromEntries(new FormData(authForm).entries());
  try {
    await send(page==="register"?"/api/auth/register":"/api/auth/login",fields);
    location.href="/dashboard";
  } catch(error) {notice(error.message);}
});
async function getPeople() { return await api("/api/people"); }
async function getGroups() { return await api("/api/channels"); }

window.WorkHub={api,send,output,button,attachmentControls,notice,getPeople,getGroups,requireLogin};
})();
