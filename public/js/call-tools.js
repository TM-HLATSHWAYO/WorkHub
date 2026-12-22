(() => {
"use strict";
const mimeMap={
 txt:"text/plain",csv:"text/csv",md:"text/markdown",pdf:"application/pdf",
 doc:"application/msword",docx:"application/vnd.openxmlformats-officedocument.wordprocessingml.document",
 xls:"application/vnd.ms-excel",xlsx:"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
 ppt:"application/vnd.ms-powerpoint",pptx:"application/vnd.openxmlformats-officedocument.presentationml.presentation",
 odt:"application/vnd.oasis.opendocument.text",ods:"application/vnd.oasis.opendocument.spreadsheet",
 rtf:"application/rtf"
};
const supported=new Set([
 ...Object.values(mimeMap),
 "image/png","image/jpeg","image/webp",
 "audio/webm","audio/ogg","audio/mp4",
 "video/mp4","video/webm"
]);
async function request(path,body){
 const response=await fetch(path,{
   method:"POST",credentials:"same-origin",
   headers:{"X-WorkHub-Request":"1","Content-Type":"application/json"},
   body:JSON.stringify(body)
 });
 const json=await response.json().catch(()=>({}));
 if(!response.ok)throw new Error(json.error||"Unable to share file");
 return json;
}
function mimeOf(file){
 const ext=(file.name.split(".").pop()||"").toLowerCase();
 return mimeMap[ext]||file.type||"application/octet-stream";
}
function readBase64(file){
 return new Promise((resolve,reject)=>{
   const reader=new FileReader();
   reader.onerror=()=>reject(new Error("Unable to read file"));
   reader.onload=()=>resolve(String(reader.result).split(",")[1]);
   reader.readAsDataURL(file);
 });
}
async function shareFile(file,target){
 if(!file)throw new Error("Select a file to share.");
 if(!file.size||file.size>5*1024*1024)throw new Error("Files must be between 1 byte and 5 MB.");
 const mime=mimeOf(file);
 if(!supported.has(mime))throw new Error("Unsupported file format.");
 const uploaded=await request("/api/files",{
   name:file.name,mime,data:await readBase64(file)
 });
 await request("/api/messages",{
   user_id:target.user_id||0,channel_id:target.channel_id||0,
   text:"Shared a file during a call",file_id:uploaded.id
 });
 return {id:uploaded.id,name:file.name};
}
function showFile(parent,file,label){
 const id=Number(file?.id);
 if(!Number.isSafeInteger(id)||id<=0)return;
 const row=document.createElement("div");row.className="call-file";
 const title=document.createElement("span");
 title.textContent=(label?label+": ":"")+String(file.name||"Shared file").slice(0,150);
 const link=document.createElement("a");link.className="file-download";
 link.href="/api/files/"+encodeURIComponent(id)+"?download=1";
 link.textContent="Download";
 row.append(title,link);parent.prepend(row);
 while(parent.children.length>12)parent.lastElementChild.remove();
}
window.WorkHubCallTools={shareFile,showFile};
})();