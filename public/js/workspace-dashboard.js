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

})();
