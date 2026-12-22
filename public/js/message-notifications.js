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
  // Company-wide project notices. Only authenticated staff may retrieve project metadata.
  let projectBaseline=null,projectsChecking=false;
  async function checkProjects(){
    if(projectsChecking||!enabled)return;
    projectsChecking=true;
    try {
      const response=await fetch("/api/projects",{
        credentials:"same-origin",
        cache:"no-store",
        headers:{"X-WorkHub-Request":"1"}
      });
      if(!response.ok)return;
      const projects=await response.json();
      if(!Array.isArray(projects))return;
      const latest=projects.reduce((highest,p)=>Math.max(highest,Number(p.id)||0),0);
      if(projectBaseline!==null && latest>projectBaseline){
        const newItems=projects.filter(p=>Number(p.id)>projectBaseline);
        if(newItems.length){
          const newest=newItems[0];
          showToast("Company project uploaded: "+String(newest.title||"New project"),"/projects");
          if(document.hidden && notificationsSupported && Notification.permission==="granted"){
            try {
              const n=new Notification("WorkHub · New company project",{
                body:"A new project was uploaded. Open WorkHub to view it.",
                tag:"workhub-company-project"
              });
              n.onclick=()=>{window.focus();location.href="/projects";n.close();};
            }catch{/* Browser or OS may suppress alerts */}
          }
        }
      }
      projectBaseline=latest;
    }catch{/* Temporary connection errors should not block other workspace features */}
    finally{projectsChecking=false;}
  }
  // Read the authenticated user ID without exposing session tokens.
  async function init(){
    try{
      const response=await fetch("/api/me",{credentials:"same-origin",headers:{"X-WorkHub-Request":"1"}});
      if(!response.ok){enabled=false;return;}
      const user=await response.json();signedInUserId=Number(user.id);
      await check();
      await checkProjects();
      const interval=setInterval(check,4000);
      const projectInterval=setInterval(checkProjects,7000);
      window.addEventListener("pagehide",()=>{clearInterval(interval);clearInterval(projectInterval);},{once:true});
      document.addEventListener("visibilitychange",()=>{
        if(!document.hidden){check();checkProjects();}
      });
    }catch{enabled=false;}
  }
  init();
})();