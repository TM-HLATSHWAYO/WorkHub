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
