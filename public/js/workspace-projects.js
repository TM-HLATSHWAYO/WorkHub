(() => {
"use strict";
const $=id=>document.getElementById(id);
const {api,send,attachmentControls,requireLogin,notice}=window.WorkHub;
const form=$("projectForm"),button=$("uploadProject"),status=$("projectStatus"),list=$("companyProjects");
function fileMime(file){
  const mimeByExtension={txt:"text/plain",md:"text/markdown",csv:"text/csv",pdf:"application/pdf",
    doc:"application/msword",docx:"application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    xls:"application/vnd.ms-excel",xlsx:"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    ppt:"application/vnd.ms-powerpoint",pptx:"application/vnd.openxmlformats-officedocument.presentationml.presentation",
    odt:"application/vnd.oasis.opendocument.text",ods:"application/vnd.oasis.opendocument.spreadsheet",
    rtf:"application/rtf"};
  return mimeByExtension[(file.name.split(".").pop()||"").toLowerCase()]||file.type||"application/octet-stream";
}
async function uploadAttachment(file){
  if(file.size===0 || file.size>5*1024*1024)throw new Error("Attachment must be between 1 byte and 5 MB.");
  const data=await new Promise((resolve,reject)=>{
    const reader=new FileReader();
    reader.onerror=()=>reject(new Error("Could not read attachment"));
    reader.onload=()=>resolve(String(reader.result).split(",")[1]);
    reader.readAsDataURL(file);
  });
  return send("/api/files",{name:file.name,mime:fileMime(file),data});
}
function showProject(project){
  const article=document.createElement("article");article.className="shared-file project-item";
  const heading=document.createElement("h3");heading.textContent=project.title;article.appendChild(heading);
  const meta=document.createElement("p");meta.className="small";
  const date=new Date(project.created_at.replace(" ","T")+"Z");
  meta.textContent="Uploaded by "+project.uploaded_by+" · "+(Number.isNaN(date.getTime())?project.created_at:date.toLocaleString());
  article.appendChild(meta);
  if(project.description){
    const desc=document.createElement("p");desc.textContent=project.description;article.appendChild(desc);
  }
  if(project.file_id>0){
    const label=document.createElement("p");label.className="small";label.textContent="Project attachment";
    article.appendChild(label);
    article.appendChild(attachmentControls(project.file_id,project.filename,project.mime));
  }
  return article;
}
async function refresh(){
  const projects=await api("/api/projects");
  list.replaceChildren();
  if(!projects.length){const p=document.createElement("p");p.className="empty-state";p.textContent="No company projects have been uploaded yet.";list.appendChild(p);}
  else for(const project of projects)list.appendChild(showProject(project));
}
form.addEventListener("submit",async e=>{
  e.preventDefault();notice("");button.disabled=true;status.textContent="Uploading project…";
  try{
    const values=new FormData(form);
    const file=$("projectAttachment").files[0];
    const uploaded=file?await uploadAttachment(file):null;
    await send("/api/projects",{
      title:String(values.get("title")||"").trim(),
      description:String(values.get("description")||"").trim(),
      file_id:uploaded?.id||0
    });
    form.reset();status.textContent="Project uploaded successfully.";
    await refresh();
  }catch(e){status.textContent="";notice(e.message);}
  finally{button.disabled=false;}
});
$("reloadProjects").onclick=()=>refresh().catch(e=>notice(e.message));
(async()=>{if(!await requireLogin())return;try{await refresh();}catch(e){notice(e.message);}})();
})();