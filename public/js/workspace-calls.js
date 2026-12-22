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
  let stream=null,roomId=0,lastSignal=0,poll=null,screenMedia=null,handUp=false;
  const peers=new Map(), remoteVideos=new Map(),remoteStreams=new Map(),hands=new Map();
  const tools=window.WorkHubCallTools;
  const videoSender=pc=>pc.getTransceivers().find(t=>t.receiver.track.kind==="video")?.sender;
  function refreshHands(){
    const list=$("raisedHands");list.replaceChildren();
    if(handUp){const label=document.createElement("span");label.className="call-hand";label.textContent="You raised your hand";list.append(label);}
    for(const [id,raised] of hands){
      if(!raised)continue;
      const label=document.createElement("span");label.className="call-hand";
      label.textContent="Employee "+id+" raised a hand";list.append(label);
    }
  }
  function collaboration(active){
    $("shareScreen").disabled=!active;$("raiseHand").disabled=!active;$("callFile").disabled=!active;
    if(!active){handUp=false;hands.clear();refreshHands();$("raiseHand").textContent="Raise hand";$("raiseHand").setAttribute("aria-pressed","false");
      $("callSharedFiles").replaceChildren();$("sharingState").textContent="Join a call to share your screen, raise your hand, or send a file.";}
  }
  async function stopScreen(announce=true){
    if(!screenMedia)return;
    const old=screenMedia;screenMedia=null;
    old.getTracks().forEach(track=>{track.onended=null;track.stop();});
    const restore=stream?.getVideoTracks()[0]||null;
    await Promise.all([...peers.values()].map(pc=>videoSender(pc)?.replaceTrack(restore)).filter(Boolean));
    $("localVideo").srcObject=stream;
    $("shareScreen").textContent="Share screen";
    $("shareScreen").setAttribute("aria-pressed","false");
    $("sharingState").textContent="Screen sharing stopped.";
    if(announce&&roomId)await signal("screen","down").catch(e=>notice(e.message));
  }
  async function toggleScreen(){
    if(screenMedia){await stopScreen();return;}
    if(!roomId)return;
    if(!navigator.mediaDevices?.getDisplayMedia)throw new Error("Screen sharing is unavailable in this browser. Try desktop Chrome or Edge over HTTPS.");
    const display=await navigator.mediaDevices.getDisplayMedia({video:true,audio:false});
    const track=display.getVideoTracks()[0];
    if(!track){display.getTracks().forEach(t=>t.stop());throw new Error("No screen was selected.");}
    try{
      await Promise.all([...peers.values()].map(pc=>videoSender(pc)?.replaceTrack(track)).filter(Boolean));
      screenMedia=display;track.onended=()=>stopScreen().catch(e=>notice(e.message));
      $("localVideo").srcObject=display;
      $("shareScreen").textContent="Stop sharing";
      $("shareScreen").setAttribute("aria-pressed","true");
      $("sharingState").textContent="Your screen is being shared with this group.";
      await signal("screen","up");
    }catch(e){await stopScreen(false).catch(()=>{});display.getTracks().forEach(t=>t.stop());throw e;}
  }
  const status=text=>$("callStatus").textContent=text;
  // Public STUN helps resolve addresses; a TURN server is needed in restrictive networks.
  const config={iceServers:[{urls:"stun:stun.l.google.com:19302"}]};
  async function signal(kind,payload="",to=0){
    return send("/api/call/signals",{channel_id:roomId,kind,payload,to});
  }
  function removePeer(id){
    peers.get(id)?.close();peers.delete(id);remoteVideos.get(id)?.remove();remoteVideos.delete(id);remoteStreams.delete(id);
    hands.delete(id);refreshHands();
  }
  function peer(id){
    if(peers.has(id))return peers.get(id);
    const pc=new RTCPeerConnection(config);
    stream.getTracks().forEach(track=>pc.addTrack(track,stream));
    if(!stream.getVideoTracks().length)pc.addTransceiver("video",{direction:"sendrecv"});
    if(screenMedia)videoSender(pc)?.replaceTrack(screenMedia.getVideoTracks()[0]).catch(e=>notice(e.message));
    pc.onicecandidate=e=>{if(e.candidate)signal("ice",JSON.stringify(e.candidate),id).catch(()=>{});};
    pc.ontrack=e=>{
      let video=remoteVideos.get(id);
      if(!video){
        video=document.createElement("video");video.autoplay=true;video.playsInline=true;
        video.title="Employee "+id;$("videos").appendChild(video);remoteVideos.set(id,video);
      }
      let received=remoteStreams.get(id);
      if(!received){received=new MediaStream();remoteStreams.set(id,received);}
      if(!received.getTracks().includes(e.track))received.addTrack(e.track);
      video.srcObject=received;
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
    }else if(s.kind==="hand"){
      hands.set(s.from,s.payload==="up");refreshHands();
    }else if(s.kind==="screen"){
      $("sharingState").textContent=s.payload==="up"?"Employee "+s.from+" is sharing their screen.":"Screen sharing stopped.";
    }else if(s.kind==="file"){
      const file=JSON.parse(s.payload);
      tools.showFile($("callSharedFiles"),file,"Employee "+s.from+" shared");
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
    await stopScreen(false).catch(()=>{});
    for(const id of Array.from(peers.keys()))removePeer(id);
    stream?.getTracks().forEach(t=>t.stop());stream=null;
    $("localVideo").srcObject=null;roomId=0;lastSignal=0;
    $("startVideo").disabled=false;$("startAudio").disabled=false;$("leaveCall").disabled=true;
    collaboration(false);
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
      collaboration(true);
      notice("");status("Connected to group room. Waiting for other employees…");
    }catch(err){
      screenMedia?.getTracks().forEach(t=>t.stop());screenMedia=null;
      stream?.getTracks().forEach(t=>t.stop());stream=null;roomId=0;
      collaboration(false);notice(err.message);
    }
  }
  $("startVideo").onclick=()=>join(true);
  $("startAudio").onclick=()=>join(false);
  $("leaveCall").onclick=()=>leave();
  $("shareScreen").onclick=()=>toggleScreen().catch(e=>notice(e.message));
  $("raiseHand").onclick=async()=>{
    if(!roomId)return;
    const next=!handUp;
    try {
      await signal("hand",next?"up":"down");
      handUp=next;$("raiseHand").textContent=next?"Lower hand":"Raise hand";
      $("raiseHand").setAttribute("aria-pressed",String(next));refreshHands();
    }catch(e){notice(e.message);}
  };
  $("callFile").onchange=async event=>{
    const input=event.target,file=input.files[0];if(!file||!roomId)return;
    input.disabled=true;$("sharingState").textContent="Sharing file…";
    try{
      const data=await tools.shareFile(file,{channel_id:roomId});
      tools.showFile($("callSharedFiles"),data,"You shared");
      await signal("file",JSON.stringify(data));
      $("sharingState").textContent="File shared with the group and saved in Messages.";
    }catch(e){notice(e.message);$("sharingState").textContent="File sharing failed.";}
    finally{input.value="";input.disabled=!roomId;}
  };
  window.addEventListener("beforeunload",()=>{
    screenMedia?.getTracks().forEach(t=>t.stop());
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
