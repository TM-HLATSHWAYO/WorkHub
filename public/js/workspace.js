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
if (page==="dashboard") (async () => {
  const me=await requireLogin();if(!me)return;
  $("welcome").textContent="Signed in as " + me.email;
  try {const people=await getPeople();const el=$("people");
    people.filter(person=>person.id!==me.id).forEach(person=>output(el,(person.name||person.email)+" · "+person.role));
    if (people.length===1)output(el,"No other employees have registered yet.");
    const inbox=await api("/api/inbox");
    const list=$("inbox");
    if(list) {
      if(!inbox.some(p=>p.last_message_id))output(list,"No messages yet. Start a conversation with a colleague.");
      for(const person of inbox.filter(p=>p.last_message_id)) {
        const link=document.createElement("a");
        link.href="/messages?user_id="+encodeURIComponent(person.id);
        link.className="inbox-item";
        const summary=document.createElement("strong");
        summary.textContent=person.name + (person.unread ? " · "+person.unread+" unread" : "");
        const preview=document.createElement("span");
        preview.textContent=(person.last_sender_id===me.id?"You: ":"")+ (person.last_message||"File attachment");
        link.append(summary,preview);list.append(link);
      }
    }
  }catch(e){notice(e.message);}
})();
if(page==="messages") {
  let choice=null, poll=null, voiceRecorder=null, voiceChunks=[], voiceBlob=null, contacts=[];
  const thread=$("thread"), peoplePanel=$("people"), channelsPanel=$("channels");
  function setChoice(kind,id,name) {
    choice={kind,id,name};$("conversationTitle").textContent=name;
    document.body.dataset.activeMessageUser=kind==="user"?String(id):"";
    const callButton=$("callColleague");
    if(callButton) {
      callButton.hidden=kind!=="user";
      callButton.href="/direct-call?user_id="+encodeURIComponent(id);
    }
    for(const el of document.querySelectorAll(".selection"))el.classList.remove("selected");
    refresh();
    if(poll)clearInterval(poll);
    poll=setInterval(()=>{if(!document.hidden)refresh().catch(()=>{});},2500);
  }
  async function refresh(){
    if(!choice)return;
    const selected=choice;
    const query=choice.kind==="channel"?"channel_id=":"user_id=";
    const messages=await api("/api/messages?"+query+encodeURIComponent(choice.id));
    if(choice!==selected)return;
    thread.replaceChildren();
    for(const message of messages){
      const item=document.createElement("div");item.className="bubble"+(message.sender_id===currentUser.id?" mine":"");
      output(item,(message.sender_id===currentUser.id?"You":selected.name)+": "+message.body);
      if(message.body && message.sender_id!==currentUser.id){
        const reply=document.createElement("button");
        reply.type="button";reply.className="reply-button";reply.textContent="Reply";
        reply.addEventListener("click",()=>{
          const textarea=$("messageForm").querySelector("textarea");
          textarea.value="Replying to: "+message.body.slice(0,100)+"\n";
          textarea.focus();textarea.setSelectionRange(textarea.value.length,textarea.value.length);
        });
        item.appendChild(reply);
      }
      if(message.file_id>0)item.appendChild(attachmentControls(message.file_id,message.filename,message.mime));
      output(item,message.created_at,"small");thread.appendChild(item);
    }
    thread.scrollTop=thread.scrollHeight;
    if(selected.kind==="user"){
      await send("/api/messages/read",{user_id:selected.id}).catch(()=>{});
      updateInbox().catch(()=>{});
    }
  }
  async function updateInbox(){
    contacts=await api("/api/inbox");
    const panel=$("people");
    panel.replaceChildren();
    for(const p of contacts){
      const unread=p.unread>0?" · "+p.unread+" unread":"";
      const preview=p.last_message ? " — "+p.last_message.slice(0,45) : "";
      const item=button(panel,p.name+unread+preview,()=>setChoice("user",p.id,p.name));
      item.classList.toggle("selected",choice?.kind==="user"&&choice.id===p.id);
      const link=document.createElement("a");
      link.href="/direct-call?user_id="+encodeURIComponent(p.id);
      link.className="call-link";link.textContent="Video call "+p.name;
      panel.appendChild(link);
    }
  }
  async function loadContacts(){
    const groups=await getGroups();
    await updateInbox();channelsPanel.replaceChildren();
    for(const g of groups)button(channelsPanel,g.name,()=>setChoice("channel",g.id,g.name));
    const requested=Number(new URLSearchParams(location.search).get("user_id")||0);
    const person=contacts.find(p=>p.id===requested);
    if(person)setChoice("user",person.id,person.name);
  }
  $("groupForm").addEventListener("submit",async e=>{
    e.preventDefault();try{
      const name=new FormData(e.target).get("name").trim();
      const group=await send("/api/channels",{name});
      e.target.reset();await loadContacts();setChoice("channel",group.id,group.name);
      notice("Group created. Add members from the group controls below.");
      await groupMembersUI(group.id);
    }catch(err){notice(err.message);}
  });
  async function groupMembersUI(groupId) {
    const people=await getPeople();
    let selector=$("groupMemberForm");
    if(!selector){selector=document.createElement("form");selector.id="groupMemberForm";
      const select=document.createElement("select");select.name="user_id";select.required=true;selector.appendChild(select);
      const submit=document.createElement("button");submit.textContent="Add employee to group";selector.appendChild(submit);
      $("channels").after(selector);
      selector.addEventListener("submit",async event=>{
        event.preventDefault();
        try{await send("/api/channels/join",{channel_id:selector.dataset.channel,user_id:Number(select.value)});notice("Employee added to group.");}
        catch(err){notice(err.message);}
      });
    }
    selector.dataset.channel=String(groupId);
    const select=selector.querySelector("select");select.replaceChildren();
    for(const p of people.filter(x=>x.id!==currentUser.id)){
      const opt=document.createElement("option");opt.value=p.id;opt.textContent=p.name||p.email;select.appendChild(opt);
    }
  }
  const attach=$("attachment");
  async function upload(blob,name) {
    if(blob.size>5*1024*1024)throw new Error("Files must be 5 MB or less");
    const b64=await new Promise((resolve,reject)=>{
      const reader=new FileReader();reader.onerror=()=>reject(new Error("Unable to read file"));
      reader.onload=()=>resolve(String(reader.result).split(",")[1]);reader.readAsDataURL(blob);
    });
    return await send("/api/files",{name,mime:blob.type||"application/octet-stream",data:b64});
  }
  $("recordVoice").addEventListener("click",async()=>{
    try{
      if(voiceRecorder && voiceRecorder.state==="recording"){voiceRecorder.stop();$("recordVoice").textContent="Record voice note";return;}
      if(!navigator.mediaDevices?.getUserMedia || typeof MediaRecorder==="undefined")
        throw new Error("Voice recording is not supported in this browser.");
      const stream=await navigator.mediaDevices.getUserMedia({audio:true});
      const format=["audio/webm","audio/ogg","audio/mp4"].find(t=>MediaRecorder.isTypeSupported(t));
      if(!format){stream.getTracks().forEach(t=>t.stop());throw new Error("No supported recording format");}
      voiceChunks=[];voiceBlob=null;voiceRecorder=new MediaRecorder(stream,{mimeType:format});
      voiceRecorder.ondataavailable=e=>{if(e.data.size)voiceChunks.push(e.data);};
      voiceRecorder.onstop=()=>{
        voiceBlob=new Blob(voiceChunks,{type:format});stream.getTracks().forEach(t=>t.stop());
        $("recordStatus").textContent="Voice note ready ("+Math.ceil(voiceBlob.size/1024)+" KB). Press Send.";
      };
      voiceRecorder.start();$("recordVoice").textContent="Stop recording";
      $("recordStatus").textContent="Recording voice note…";
    }catch(err){notice(err.message);}
  });
  $("messageForm").addEventListener("submit",async e=>{
    e.preventDefault();if(!choice){notice("Choose an employee or group first");return;}
    const text=new FormData(e.target).get("text");
    try{
      if(voiceRecorder?.state==="recording")throw new Error("Stop recording before sending");
      let file_id=0;
      const file=attach.files[0], pending=voiceBlob||file;
      if(pending) {
        const extension=pending.type==="audio/ogg"?"ogg":pending.type==="audio/mp4"?"m4a":"webm";
        const name=voiceBlob?"voice-"+Date.now()+"."+extension:file.name;
        file_id=(await upload(pending,name)).id;
      }
      if(!text.trim() && !file_id)throw new Error("Write a message or attach a file");
      await send("/api/messages",{
        user_id:choice.kind==="user"?choice.id:0,
        channel_id:choice.kind==="channel"?choice.id:0,
        text,file_id
      });
      e.target.reset();voiceBlob=null;$("recordStatus").textContent="";
      await refresh();notice("");
    }catch(err){notice(err.message);}
  });
  (async()=>{if(!await requireLogin())return;try{await loadContacts();}catch(err){notice(err.message);}})();
  window.addEventListener("beforeunload",()=>{if(poll)clearInterval(poll);});
}
if(page==="calls"){
  async function refreshHistory(){
    const root=$("callHistory");if(!root)return;
    try {
      const history=await api("/api/call/history");
      root.replaceChildren();
      if(!history.length){output(root,"No calls yet.");return;}
      for(const call of history.slice().sort((a,b)=>b.started_at.localeCompare(a.started_at))){
        const entry=document.createElement("article");entry.className="history-entry";
        const info=document.createElement("div");
        output(info,call.name,"strong");
        const parsed=new Date(call.started_at.replace(" ","T")+"Z");
        const when=Number.isNaN(parsed.getTime())?call.started_at:parsed.toLocaleString();
        const seconds=call.duration_seconds;
        const length=seconds?" · "+Math.floor(seconds/60)+"m "+(seconds%60)+"s":"";
        output(info,(call.type==="group"?"Group call":(call.direction==="outgoing"?"Outgoing":"Incoming")+" "+call.type+" call")+" · "+call.status+" · "+when+length);
        const link=document.createElement("a");link.className="file-download";
        link.href=call.type==="group"?"/calls":"/direct-call?user_id="+encodeURIComponent(call.user_id);
        link.textContent=call.type==="group"?"Group calls":"Call again";
        entry.append(info,link);root.append(entry);
      }
    }catch(e){root.textContent="Unable to load call history: "+e.message;}
  }
  refreshHistory();
  setInterval(()=>{if(!document.hidden)refreshHistory();},10000);
  let stream=null,roomId=0,lastSignal=0,poll=null;
  const peers=new Map(), remoteVideos=new Map();
  const status=text=>$("callStatus").textContent=text;
  // Public STUN helps resolve addresses; a TURN server is needed in restrictive networks.
  const config={iceServers:[{urls:"stun:stun.l.google.com:19302"}]};
  async function signal(kind,payload="",to=0){
    return send("/api/call/signals",{channel_id:roomId,kind,payload,to});
  }
  function removePeer(id){
    peers.get(id)?.close();peers.delete(id);remoteVideos.get(id)?.remove();remoteVideos.delete(id);
  }
  function peer(id){
    if(peers.has(id))return peers.get(id);
    const pc=new RTCPeerConnection(config);
    stream.getTracks().forEach(track=>pc.addTrack(track,stream));
    pc.onicecandidate=e=>{if(e.candidate)signal("ice",JSON.stringify(e.candidate),id).catch(()=>{});};
    pc.ontrack=e=>{
      let video=remoteVideos.get(id);
      if(!video){
        video=document.createElement("video");video.autoplay=true;video.playsInline=true;
        video.title="Employee "+id;$("videos").appendChild(video);remoteVideos.set(id,video);
      }
      video.srcObject=e.streams[0];
    };
    pc.onconnectionstatechange=()=>{
      if(pc.connectionState==="failed"||pc.connectionState==="closed")removePeer(id);
    };
    peers.set(id,pc);return pc;
  }
  async function offer(id) {
    const pc=peer(id);
    const desc=await pc.createOffer();await pc.setLocalDescription(desc);
    await signal("offer",JSON.stringify(pc.localDescription),id);
  }
  async function handle(s){
    if(s.kind==="join"){
      // Existing participants initiate to the newcomer, not vice versa.
      await offer(s.from);
    }else if(s.kind==="leave"){removePeer(s.from);}
    else if(s.kind==="offer"){
      const pc=peer(s.from);await pc.setRemoteDescription(JSON.parse(s.payload));
      const answer=await pc.createAnswer();await pc.setLocalDescription(answer);
      await signal("answer",JSON.stringify(pc.localDescription),s.from);
    }else if(s.kind==="answer"){
      const pc=peers.get(s.from);
      if(pc && pc.signalingState==="have-local-offer")await pc.setRemoteDescription(JSON.parse(s.payload));
    }else if(s.kind==="ice"){
      const pc=peers.get(s.from);
      if(pc && pc.remoteDescription)await pc.addIceCandidate(JSON.parse(s.payload));
    }
  }
  async function pollSignals(){
    if(!roomId)return;
    const signals=await api("/api/call/signals?channel_id="+roomId+"&after="+lastSignal);
    for(const s of signals){lastSignal=Math.max(lastSignal,s.id);try{await handle(s);}catch(e){status("Call connection issue: "+e.message);}}
  }
  async function leave(){
    if(!roomId)return;
    try{await signal("leave");}catch{}
    if(poll)clearInterval(poll);poll=null;
    for(const id of Array.from(peers.keys()))removePeer(id);
    stream?.getTracks().forEach(t=>t.stop());stream=null;
    $("localVideo").srcObject=null;roomId=0;lastSignal=0;
    $("startVideo").disabled=false;$("startAudio").disabled=false;$("leaveCall").disabled=true;
    status("You left the call.");
  }
  async function join(video){
    if(roomId)return;
    const chosen=Number($("callRoom").value);
    if(!chosen){notice("Choose a group first");return;}
    try{
      stream=await navigator.mediaDevices.getUserMedia({audio:true,video});
      roomId=chosen;$("localVideo").srcObject=stream;
      const existing=await api("/api/call/signals?channel_id="+roomId+"&after=0");
      lastSignal=existing.reduce((n,s)=>Math.max(n,s.id),0);
      await signal("join");
      poll=setInterval(()=>pollSignals().catch(err=>status(err.message)),1200);
      $("startVideo").disabled=true;$("startAudio").disabled=true;$("leaveCall").disabled=false;
      notice("");status("Connected to group room. Waiting for other employees…");
    }catch(err){
      stream?.getTracks().forEach(t=>t.stop());stream=null;roomId=0;
      notice(err.message);
    }
  }
  $("startVideo").onclick=()=>join(true);
  $("startAudio").onclick=()=>join(false);
  $("leaveCall").onclick=()=>leave();
  window.addEventListener("beforeunload",()=>{
    stream?.getTracks().forEach(t=>t.stop());
    for(const pc of peers.values())pc.close();
  });
  (async()=>{if(!await requireLogin())return;try{
    for(const group of await getGroups()){
      const op=document.createElement("option");op.value=group.id;op.textContent=group.name;$("callRoom").appendChild(op);
    }
  }catch(err){notice(err.message);}})();
}
if(page==="files") (async()=>{
  if(!await requireLogin())return;
  const list=$("sharedFiles");
  if(!list)return;
  try{
    const files=await api("/api/files");
    list.replaceChildren();
    if(!files.length){output(list,"No files have been shared yet. Send one from a conversation.");return;}
    for(const file of files){
      const card=document.createElement("article");card.className="shared-file";
      output(card,file.filename,"strong");
      output(card,(file.mine?"Uploaded by you":"Shared with you")+" · "+
        (Math.ceil(file.size/1024)||1)+" KB · "+file.created_at,"small");
      card.appendChild(attachmentControls(file.id,file.filename,file.mime));
      list.appendChild(card);
    }
  }catch(e){notice(e.message);}
})();
})();
