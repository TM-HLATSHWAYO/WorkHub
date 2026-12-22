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
const fileLink = (id,name) => {
  const a=document.createElement("a");a.href="/api/files/"+id;a.textContent="Download " + (name||"file");a.style.textDecoration="underline";a.setAttribute("download","");return a;
};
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
      if(message.file_id>0)item.appendChild(fileLink(message.file_id,message.filename));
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
if(page==="files"){requireLogin();}
})();
