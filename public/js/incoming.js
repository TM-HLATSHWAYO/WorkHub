(() => {
  "use strict";
  if (!["messages","dashboard","calls"].includes(document.body.dataset.page)) return;
  let activeCall="",timer=null;
  async function request(path,body) {
    const response=await fetch(path,{credentials:"same-origin",...(body?{method:"POST",body:JSON.stringify(body)}:{}),headers:{"X-WorkHub-Request":"1",...(body?{"Content-Type":"application/json"}:{})}});
    if(!response.ok)throw new Error("Request failed");
    return response.json();
  }
  async function check() {
    if(document.hidden)return;
    const invitations=await request("/api/call/direct/invites");
    const invitation=invitations[0];
    const existing=document.getElementById("callBanner");
    if(!invitation) {
      existing?.remove();activeCall="";
      return;
    }
    if(existing && activeCall===invitation.call_id)return;
    existing?.remove();activeCall=invitation.call_id;
    const banner=document.createElement("section");
    banner.className="incoming-call";banner.id="callBanner";banner.setAttribute("aria-live","polite");
    const message=document.createElement("strong");
    message.textContent=invitation.name+" is calling you.";
    const actions=document.createElement("div");
    const answer=document.createElement("a");answer.className="action-link";
    answer.href="/direct-call?user_id="+encodeURIComponent(invitation.from)+"&call_id="+encodeURIComponent(invitation.call_id);
    answer.textContent="Answer call";
    const decline=document.createElement("button");
    decline.textContent="Decline";decline.type="button";
    decline.onclick=async()=>{
      try{await request("/api/call/direct/signals",{user_id:invitation.from,call_id:invitation.call_id,kind:"decline",payload:""});}
      catch(e){console.warn("Unable to decline call",e);}
      banner.remove();activeCall="";
    };
    actions.append(answer,decline);banner.append(message,actions);
    const main=document.querySelector("main");
    if(main)main.prepend(banner);
  }
  timer=setInterval(()=>check().catch(()=>{}),3000);
  check().catch(()=>{});
  window.addEventListener("pagehide",()=>clearInterval(timer));
})();