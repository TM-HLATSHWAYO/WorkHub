(() => {
"use strict";
const $=id=>document.getElementById(id);
const notice=text=>{const n=$("notice");n.textContent=text||"";n.hidden=!text;};
const status=text=>$("callStatus").textContent=text;
async function api(path,options={}) {
  const response=await fetch(path,{credentials:"same-origin",...options,headers:{"X-WorkHub-Request":"1",...(options.body?{"Content-Type":"application/json"}:{})}});
  const json=await response.json().catch(()=>({}));
  if(!response.ok)throw new Error(json.error||"Request failed");
  return json;
}
const post=(path,body)=>api(path,{method:"POST",body:JSON.stringify(body)});
const config={iceServers:[{urls:"stun:stun.l.google.com:19302"}]};
let me=null, partner=0, callId="",stream=null,peer=null,last=0;
let polling=false,invitesPolling=false,initiator=false,signalTimer=null,inviteTimer=null,seenInvites=new Set();
let queuedIce=[],connectionReported=false;
async function refreshHistory(){
  const root=$("callHistory");if(!root)return;
  try {
    const history=await api("/api/call/history");
    renderHistory(root,history);
  } catch(e){root.textContent="Unable to load call history: "+e.message;}
}
function renderHistory(root,history){
  root.replaceChildren();
  if(!history.length){const p=document.createElement("p");p.textContent="No calls yet.";root.appendChild(p);return;}
  for(const call of history.slice().sort((a,b)=>b.started_at.localeCompare(a.started_at))){
    const line=document.createElement("article");line.className="history-entry";
    const info=document.createElement("div");
    const name=document.createElement("strong");name.textContent=call.name;
    const details=document.createElement("p");
    const date=new Date(call.started_at.replace(" ","T")+"Z");
    const time=Number.isNaN(date.getTime())?call.started_at:date.toLocaleString();
    const duration=call.duration_seconds>0?" · "+Math.floor(call.duration_seconds/60)+"m "+(call.duration_seconds%60)+"s":"";
    details.textContent=(call.type==="group"?"Group call":(call.direction==="outgoing"?"Outgoing":"Incoming")+" "+(call.type==="video"?"video":"voice")+" call")+" · "+call.status+" · "+time+duration;
    info.append(name,details);
    const link=document.createElement("a");link.className="file-download";
    link.href=call.type==="group"?"/calls":"/direct-call?user_id="+encodeURIComponent(call.user_id);
    link.textContent=call.type==="group"?"Group calls":"Call again";
    line.append(info,link);root.appendChild(line);
  }
}
function showActive(active) {
  $("callVideo").disabled=active;$("callAudio").disabled=active;$("hangup").disabled=!active;
  $("colleague").disabled=active;
}
async function emit(kind,payload="") {
  if(!partner||!callId)return;
  return post("/api/call/direct/signals",{call_id:callId,user_id:partner,kind,payload});
}
function stopLocal() {
  for(const t of stream?.getTracks()||[])t.stop();
  stream=null;$("localVideo").srcObject=null;
  if(peer){peer.onicecandidate=null;peer.ontrack=null;peer.close();peer=null;}
  $("remoteVideo").srcObject=null;queuedIce=[];
}
function reset(text) {
  if(signalTimer)clearInterval(signalTimer);
  signalTimer=null;polling=false;stopLocal();
  partner=0;callId="";last=0;initiator=false;connectionReported=false;
  refreshHistory().catch(()=>{});
  showActive(false);status(text||"Call ended.");
}
async function hangup(kind="leave") {
  if(callId && partner)await emit(kind).catch(()=>{});
  reset(kind==="decline"?"Call declined.":"Call ended.");
}
async function enableMedia(video) {
  if(!window.isSecureContext)
    throw new Error("Video calls require HTTPS. Open WorkHub using its secure https:// address, not the local http://192.168... address.");
  if(!navigator.mediaDevices?.getUserMedia)
    throw new Error("Camera/microphone access is unavailable. Enable camera and microphone permissions in Chrome.");
  if(!window.RTCPeerConnection)
    throw new Error("This browser does not support WebRTC calls.");
  stream=await navigator.mediaDevices.getUserMedia({audio:true,video});
  $("localVideo").srcObject=stream;
  showActive(true);
}
function makePeer(){
  if(peer)return peer;
  peer=new RTCPeerConnection(config);
  for(const track of stream.getTracks())peer.addTrack(track,stream);
  peer.ontrack=e=>{$("remoteVideo").srcObject=e.streams[0];status("Connected to colleague.");};
  peer.onicecandidate=e=>{if(e.candidate)emit("ice",JSON.stringify(e.candidate)).catch(err=>notice(err.message));};
  peer.onconnectionstatechange=()=>{
    if(peer?.connectionState==="connected"){
      status("In call.");
      if(!connectionReported){connectionReported=true;emit("connected").catch(err=>notice(err.message));}
    }
    if(peer?.connectionState==="failed")status("Connection failed. A TURN relay may be required.");
  };
  return peer;
}
async function consumeQueuedIce() {
  if(!peer?.remoteDescription)return;
  for(const item of queuedIce.splice(0))await peer.addIceCandidate(item);
}
async function offer(){
  const pc=makePeer();
  const description=await pc.createOffer();
  await pc.setLocalDescription(description);
  await emit("offer",JSON.stringify(pc.localDescription));
  status("Calling colleague…");
}
async function handle(signal){
  if(signal.kind==="decline"){reset("Colleague declined the call.");return;}
  if(signal.kind==="leave"){reset("Colleague ended the call.");return;}
  if(!stream)return;
  if(signal.kind==="accept" && initiator){await offer();return;}
  if(signal.kind==="offer" && !initiator){
    const pc=makePeer();
    await pc.setRemoteDescription(JSON.parse(signal.payload));
    await consumeQueuedIce();
    const answer=await pc.createAnswer();
    await pc.setLocalDescription(answer);
    await emit("answer",JSON.stringify(pc.localDescription));
    status("Connecting…");return;
  }
  if(signal.kind==="answer" && initiator && peer?.signalingState==="have-local-offer"){
    await peer.setRemoteDescription(JSON.parse(signal.payload));
    await consumeQueuedIce();return;
  }
  if(signal.kind==="ice"){
    const candidate=JSON.parse(signal.payload);
    if(peer?.remoteDescription)await peer.addIceCandidate(candidate);
    else queuedIce.push(candidate);
  }
}
async function fetchSignals(){
  if(polling || !partner || !callId)return;
  polling=true;
  try{
    const query=new URLSearchParams({user_id:String(partner),call_id:callId,after:String(last)});
    const signals=await api("/api/call/direct/signals?"+query);
    for(const item of signals){
      last=Math.max(last,item.id);
      await handle(item);
      if(!callId)break;
    }
  } finally {polling=false;}
}
function startPolling(){
  if(signalTimer)clearInterval(signalTimer);
  signalTimer=setInterval(()=>fetchSignals().catch(e=>notice(e.message)),1000);
}
async function start(video){
  const id=Number($("colleague").value);
  if(!Number.isSafeInteger(id) || id<=0 || id===me.id){notice("Choose a colleague first.");return;}
  partner=id;
  // Unique call identifier keeps old invites and ICE candidates out of new calls.
  callId=crypto.randomUUID();initiator=true;last=0;
  try {
    await enableMedia(video);
    await emit("invite",video?"video":"audio");
    refreshHistory().catch(()=>{});
    status("Ringing colleague. They can answer from their WorkHub page.");
    notice("");startPolling();
  }catch(e){reset("Unable to start call.");notice(e.message);}
}
async function accept(video){
  const incoming=$("incoming").dataset;
  const id=Number(incoming.user),cid=incoming.call;
  if(!id||!cid)return;
  $("incoming").hidden=true;
  partner=id;callId=cid;initiator=false;last=0;
  try{
    await enableMedia(video);
    // Start from the stored invite: only signals sent after it belong to this call flow.
    await emit("accept");
    refreshHistory().catch(()=>{});
    status("Answering colleague…");startPolling();
    notice("");
  }catch(e){reset("Unable to answer call.");notice(e.message);await post("/api/call/direct/signals",{user_id:id,call_id:cid,kind:"decline",payload:""}).catch(()=>{});}
}
async function inviteCheck(){
  if(invitesPolling || callId)return;
  invitesPolling=true;
  try{
    const invites=await api("/api/call/direct/invites");
    const fresh=invites.find(x=>!seenInvites.has(x.call_id));
    if(fresh && !$("incoming").dataset.call){
      seenInvites.add(fresh.call_id);
      $("incoming").dataset.user=String(fresh.from);
      $("incoming").dataset.call=fresh.call_id;
      $("callerName").textContent=fresh.name+" is calling you.";
      $("incoming").hidden=false;
      status("Incoming call from "+fresh.name);
    }
  }finally{invitesPolling=false;}
}
$("callVideo").onclick=()=>start(true);
$("callAudio").onclick=()=>start(false);
$("acceptVideo").onclick=()=>accept(true);
$("acceptAudio").onclick=()=>accept(false);
$("hangup").onclick=()=>hangup();
$("decline").onclick=async()=>{
  const id=Number($("incoming").dataset.user),cid=$("incoming").dataset.call;
  $("incoming").hidden=true;delete $("incoming").dataset.call;delete $("incoming").dataset.user;
  if(id&&cid)await post("/api/call/direct/signals",{user_id:id,call_id:cid,kind:"decline",payload:""}).catch(()=>{});
  status("Call declined.");refreshHistory().catch(()=>{});
};
window.addEventListener("beforeunload",()=>{
  if(callId && partner) {
    // Keepalive sends the end event during navigation so history is accurate.
    fetch("/api/call/direct/signals",{
      method:"POST",credentials:"same-origin",keepalive:true,
      headers:{"Content-Type":"application/json","X-WorkHub-Request":"1"},
      body:JSON.stringify({call_id:callId,user_id:partner,kind:"leave",payload:""})
    }).catch(()=>{});
  }
  for(const track of stream?.getTracks()||[])track.stop();
  if(peer)peer.close();
});
(async()=>{
  try{
    me=await api("/api/me");
    const people=await api("/api/people");
    for(const p of people.filter(x=>x.id!==me.id)){
      const option=document.createElement("option");
      option.value=p.id;option.textContent=p.name||p.email;
      $("colleague").appendChild(option);
    }
    const url=new URLSearchParams(location.search);
    const intended=Number(url.get("user_id")||0);
    if(people.some(x=>x.id===intended))$("colleague").value=String(intended);
    const incomingCall=url.get("call_id");
    if(incomingCall && intended>0 && intended!==me.id){
      const invites=await api("/api/call/direct/invites");
      const invite=invites.find(x=>x.call_id===incomingCall && x.from===intended);
      if(invite){
        $("incoming").dataset.call=invite.call_id;$("incoming").dataset.user=String(invite.from);
        $("callerName").textContent=invite.name+" is calling you.";$("incoming").hidden=false;
      }
    }
    await refreshHistory();
    await inviteCheck();
    inviteTimer=setInterval(()=>inviteCheck().catch(e=>notice(e.message)),2500);
  }catch(e){notice(e.message);if(!me)location.href="/login";}
})();
})();