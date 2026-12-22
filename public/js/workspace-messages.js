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
    const search=$("contactSearch")?.value.trim().toLowerCase()||"";
    const visible=contacts.filter(p=>(p.name+" "+p.email).toLowerCase().includes(search));
    if(!visible.length)output(panel,search?"No employees match your search.":"No colleagues are available.");
    for(const p of visible){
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
  $("contactSearch")?.addEventListener("input",()=>updateInbox().catch(err=>notice(err.message)));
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
  function fileMime(file){
  const mimeByExtension={txt:"text/plain",md:"text/markdown",csv:"text/csv",pdf:"application/pdf",
    doc:"application/msword",docx:"application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    xls:"application/vnd.ms-excel",xlsx:"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    ppt:"application/vnd.ms-powerpoint",pptx:"application/vnd.openxmlformats-officedocument.presentationml.presentation",
    odt:"application/vnd.oasis.opendocument.text",ods:"application/vnd.oasis.opendocument.spreadsheet",
    rtf:"application/rtf"};
  return mimeByExtension[(file.name.split(".").pop()||"").toLowerCase()]||file.type||"application/octet-stream";
}
  async function upload(blob,name) {
    if(blob.size>5*1024*1024)throw new Error("Files must be 5 MB or less");
    const b64=await new Promise((resolve,reject)=>{
      const reader=new FileReader();reader.onerror=()=>reject(new Error("Unable to read file"));
      reader.onload=()=>resolve(String(reader.result).split(",")[1]);reader.readAsDataURL(blob);
    });
    return await send("/api/files",{name,mime:blob instanceof File?fileMime(blob):blob.type||"application/octet-stream",data:b64});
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

})();
