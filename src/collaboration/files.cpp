#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerFileRoutes(crow::SimpleApp& app, Database& database) {
    CROW_ROUTE(app,"/api/files").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto data=bodyOf(req);const auto filename=clean(value(data,"name")),mime=value(data,"mime"),encoded=value(data,"data");
            if(filename.empty() || filename.size()>150 || filename.find('/')!=std::string::npos || filename.find('\\')!=std::string::npos)
                return error("Invalid filename");
            const std::vector<std::string> types={"application/pdf","image/png","image/jpeg","image/webp","audio/webm","audio/ogg","audio/mp4","video/mp4","video/webm","text/plain","text/csv","text/markdown","application/rtf","text/rtf",
                "application/msword","application/vnd.ms-excel","application/vnd.ms-powerpoint",
                "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
                "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
                "application/vnd.openxmlformats-officedocument.presentationml.presentation",
                "application/vnd.oasis.opendocument.text","application/vnd.oasis.opendocument.spreadsheet"};
            if(std::find(types.begin(),types.end(),mime)==types.end())return error("Unsupported file type");
            if(encoded.size()>7*1024*1024)return error("File is too large (maximum 5 MB)");
            const auto bytes=base64(encoded);if(bytes.empty()||bytes.size()>5*1024*1024)return error("File must be 1 byte–5 MB");
            SessionManager session;const auto key=session.generateToken();
            std::filesystem::create_directories("data/uploads");
            const auto path=std::string("data/uploads/")+key+".bin";
            {std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
             if(!out)throw std::runtime_error("Unable to save file");}
            try {
                auto db=database.connect();auto st=sql(db.get(),"INSERT INTO attachments(owner_id,filename,mime,disk_path,byte_size) VALUES(?1,?2,?3,?4,?5)");
                bind(st.get(),1,me.id);bind(st.get(),2,filename);bind(st.get(),3,mime);bind(st.get(),4,path);bind(st.get(),5,static_cast<std::int64_t>(bytes.size()));
                finish(db.get(),st.get());crow::json::wvalue result;result["id"]=sqlite3_last_insert_rowid(db.get());result["name"]=filename;return json(std::move(result),201);
            } catch(...) {std::filesystem::remove(path);throw;}
        }catch(const std::exception& e){return error(e.what());}
    });
    // List files the signed-in employee owns or has received through a conversation.
    CROW_ROUTE(app,"/api/files").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            auto db=database.connect();
            auto st=sql(db.get(),
                "SELECT DISTINCT a.id,a.filename,a.mime,a.byte_size,a.created_at,a.owner_id "
                "FROM attachments a WHERE a.owner_id=?1 OR EXISTS "
                "(SELECT 1 FROM conversations m WHERE m.attachment_id=a.id AND "
                "(m.recipient_id=?1 OR (m.channel_id IS NOT NULL AND EXISTS "
                "(SELECT 1 FROM channel_members cm WHERE cm.channel_id=m.channel_id AND cm.user_id=?1)))) "
                "OR EXISTS (SELECT 1 FROM company_projects p WHERE p.attachment_id=a.id) "
                "ORDER BY a.id DESC LIMIT 250");
            bind(st.get(),1,me.id);
            crow::json::wvalue::list items;
            int step=SQLITE_OK;
            while((step=sqlite3_step(st.get()))==SQLITE_ROW) {
                crow::json::wvalue item;
                item["id"]=number(st.get(),0);
                item["filename"]=column(st.get(),1);
                item["mime"]=column(st.get(),2);
                item["size"]=number(st.get(),3);
                item["created_at"]=column(st.get(),4);
                item["mine"]=(number(st.get(),5)==me.id);
                items.push_back(std::move(item));
            }
            if(step!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            return json(crow::json::wvalue(std::move(items)));
        }catch(const std::exception& e) {
            std::cerr<<"Files list failed: "<<e.what()<<'\n';
            return error("Could not load files",500);
        }
    });
    // Same authorization check for preview and download; the URL query selects only presentation.
    CROW_ROUTE(app,"/api/files/<int>").methods(crow::HTTPMethod::GET)([&database](const crow::request& req,int fileId) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            if(fileId<=0)return error("Invalid file",400);
            auto db=database.connect();
            auto st=sql(db.get(),
               "SELECT COALESCE((SELECT v.disk_path FROM attachment_versions v "
               "WHERE v.attachment_id=a.id ORDER BY v.id DESC LIMIT 1),a.disk_path),"
               "a.mime,a.filename FROM attachments a WHERE a.id=?1 AND "
               "(a.owner_id=?2 OR EXISTS (SELECT 1 FROM conversations m "
               "WHERE m.attachment_id=a.id AND (m.recipient_id=?2 OR "
               "(m.channel_id IS NOT NULL AND EXISTS (SELECT 1 FROM channel_members cm "
               "WHERE cm.channel_id=m.channel_id AND cm.user_id=?2)))) "
               "OR EXISTS (SELECT 1 FROM company_projects p WHERE p.attachment_id=a.id))");
            bind(st.get(),1,static_cast<std::int64_t>(fileId));bind(st.get(),2,me.id);
            if(sqlite3_step(st.get())!=SQLITE_ROW)return error("File not found or access denied",404);
            std::string path=column(st.get(),0);
            // Version 0 is the untouched original. Other IDs must belong to this document.
            if(const char* version=req.url_params.get("version")) {
                const std::string value(version);
                if(value=="0"){
                    auto original=sql(db.get(),"SELECT disk_path FROM attachments WHERE id=?1");
                    bind(original.get(),1,static_cast<std::int64_t>(fileId));
                    if(sqlite3_step(original.get())!=SQLITE_ROW)return error("Original not found",404);
                    path=column(original.get(),0);
                } else {
                    std::int64_t versionId=0;
                    try {size_t index=0;versionId=std::stoll(value,&index);if(index!=value.size()||versionId<=0)return error("Invalid version",400);}
                    catch(...) {return error("Invalid version",400);}
                    auto historic=sql(db.get(),"SELECT disk_path FROM attachment_versions WHERE attachment_id=?1 AND id=?2");
                    bind(historic.get(),1,static_cast<std::int64_t>(fileId));bind(historic.get(),2,versionId);
                    if(sqlite3_step(historic.get())!=SQLITE_ROW)return error("Version not found",404);
                    path=column(historic.get(),0);
                }
            }
            const auto mime=column(st.get(),1);
            const auto filename=column(st.get(),2);
            const std::vector<std::string> allowed={
                "application/pdf","text/plain","image/png","image/jpeg","image/webp",
                "audio/webm","audio/ogg","audio/mp4","video/mp4","video/webm","text/csv","text/markdown","application/rtf","text/rtf",
                "application/msword","application/vnd.ms-excel","application/vnd.ms-powerpoint",
                "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
                "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
                "application/vnd.openxmlformats-officedocument.presentationml.presentation",
                "application/vnd.oasis.opendocument.text","application/vnd.oasis.opendocument.spreadsheet"};
            if(std::find(allowed.begin(),allowed.end(),mime)==allowed.end())
                return error("File type cannot be displayed",415);
            std::ifstream file(path,std::ios::binary);
            if(!file)return error("File missing on disk",404);
            std::string data((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
            const auto download=req.url_params.get("download");
            const bool save=download && std::string(download)=="1";
            crow::response resp(200,data);
            resp.set_header("Content-Type",mime);
            resp.set_header("Cache-Control","private, no-store");
            resp.set_header("X-Content-Type-Options","nosniff");
            resp.set_header("Content-Security-Policy","default-src 'none'; sandbox");
            // The app stores only approved filenames; quote escaping prevents header injection.
            std::string safeName=filename;
            safeName.erase(std::remove_if(safeName.begin(),safeName.end(),[](unsigned char c) {
                return c<32 || c==127 || c=='"' || c=='\\' || c=='/' || c==';';
            }),safeName.end());
            if(safeName.empty())safeName="attachment";
            resp.set_header("Content-Disposition",
                std::string(save?"attachment":"inline")+"; filename=\""+safeName+"\"");
            return resp;
        }catch(const std::exception& e) {
            std::cerr<<"File retrieval failed: "<<e.what()<<'\n';
            return error("Unable to retrieve file",500);
        }
    });

}
