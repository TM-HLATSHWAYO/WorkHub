(() => {
  "use strict";
  // Only authenticated workspace pages load this module.
  const messageLink=document.querySelector('.navlinks a[href="/messages"]');
  if(!messageLink)return;
  const originalTitle=document.title;
  const count=document.createElement("span");
  count.className="message-unread-badge";
  count.hidden=true;count.setAttribute("aria-label","Unread messages");
  messageLink.appendChild(count);

  const tray=document.createElement("div");
  tray.className="message-notification-tray";
  tray.setAttribute("role","status");
  tray.setAttribute("aria-live","polite");
  document.body.appendChild(tray);

  const seen=new Map();
  let signedInUserId=0;
  let initialized=false,checking=false,enabled=true;
  const params=new URLSearchParams(location.search);
  const selectedId=()=>document.body.dataset.page==="messages"?Number(document.body.dataset.activeMessageUser||params.get("user_id")||0):0;
  const notificationsSupported=window.isSecureContext && "Notification" in window;
  if(notificationsSupported && Notification.permission==="default"){
    const button=document.createElement("button");
    button.type="button";button.className="notifications-enable";
    button.textContent="Enable notifications";
    button.addEventListener("click",async()=>{
      try {
        const permission=await Notification.requestPermission();
        button.remove();
        showToast(permission==="granted"?"Browser alerts enabled while WorkHub is open.":"Browser alerts not enabled.",null);
      }catch {showToast("Unable to enable browser alerts. In-app alerts remain available.",null);}
    });
    messageLink.after(button);
  }
  function showToast(message,url){
    const alert=document.createElement("div");alert.className="message-toast";
    const label=document.createElement("span");label.textContent=message;alert.append(label);
    if(url) {
      const link=document.createElement("a");
      link.href=url;link.textContent="Open conversation";alert.append(link);
    }
    const close=document.createElement("button");close.type="button";
    close.textContent="Dismiss";close.addEventListener("click",()=>alert.remove());
    alert.append(close);tray.prepend(alert);
    while(tray.children.length>3)tray.lastElementChild.remove();
    setTimeout(()=>alert.remove(),12000);
  }
  async function check(){
    if(checking || !enabled)return;
    checking=true;
    try{
      const response=await fetch("/api/inbox",{
        credentials:"same-origin",
        headers:{"X-WorkHub-Request":"1"},
        cache:"no-store"
      });
      if(response.status===401 || response.status===403){
        enabled=false;return;
      }
      if(!response.ok)return;
      const people=await response.json();
      if(!Array.isArray(people))return;
      const unread=people.reduce((total,p)=>total+Math.max(0,Number(p.unread)||0),0);
      count.hidden=unread===0;
      count.textContent=unread>99?"99+":String(unread);
      count.setAttribute("aria-label",unread+" unread messages");
      document.title=unread?"("+unread+") "+originalTitle:originalTitle;
      for(const person of people){
        const id=Number(person.id),latest=Number(person.last_message_id)||0;
        const previous=seen.get(id);
        if(initialized && previous!==undefined && latest>previous &&
           Number(person.last_sender_id)!==0 &&
           Number(person.last_sender_id)!==signedInUserId) {
          const name=String(person.name||person.email||"A colleague");
          const url="/messages?user_id="+encodeURIComponent(id);
          // Suppress duplicate alerts for a conversation already being read.
          const reading=selectedId()===id && !document.hidden;
          if(!reading) {
            showToast("New message from "+name,url);
            if(document.hidden && notificationsSupported && Notification.permission==="granted"){
              try{
                const notification=new Notification("WorkHub · New message",{
                  body:"New message from "+name,
                  tag:"workhub-message-"+id
                });
                notification.onclick=()=>{window.focus();location.href=url;notification.close();};
              }catch {/* browser/OS may suppress background notifications */}
            }
          }
        }
        seen.set(id,Math.max(previous||0,latest));
      }
      initialized=true;
    }catch{/* A temporary offline state should not interrupt messages or calls. */}
    finally{checking=false;}
  }
  // Read the authenticated user ID without exposing session tokens.
  async function init(){
    try{
      const response=await fetch("/api/me",{credentials:"same-origin",headers:{"X-WorkHub-Request":"1"}});
      if(!response.ok){enabled=false;return;}
      const user=await response.json();signedInUserId=Number(user.id);
      await check();
      const interval=setInterval(check,4000);
      window.addEventListener("pagehide",()=>clearInterval(interval),{once:true});
      document.addEventListener("visibilitychange",()=>{if(!document.hidden)check();});
    }catch{enabled=false;}
  }
  init();
})();