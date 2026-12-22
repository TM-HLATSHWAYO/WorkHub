(() => {
"use strict";
const page=document.body.dataset.page;
const $=id=>document.getElementById(id);
const WorkHub=window.WorkHub;
if(!WorkHub)throw new Error("WorkHub shared helpers must load first");
const {api,send,output,button,attachmentControls,notice,getPeople,getGroups}=WorkHub;
let currentUser=null;
async function requireLogin(){
 currentUser=await WorkHub.requireLogin();
 return currentUser;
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

})();
