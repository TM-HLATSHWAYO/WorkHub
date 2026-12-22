#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

namespace {
bool canAccessDocument(sqlite3* db, std::int64_t documentId, std::int64_t userId) {
    auto st=sql(db,
        "SELECT 1 FROM attachments a WHERE a.id=?1 AND "
        "(a.owner_id=?2 OR EXISTS(SELECT 1 FROM company_projects p WHERE p.attachment_id=a.id) "
        "OR EXISTS(SELECT 1 FROM conversations m WHERE m.attachment_id=a.id AND "
        "(m.recipient_id=?2 OR (m.channel_id IS NOT NULL AND EXISTS "
        "(SELECT 1 FROM channel_members cm WHERE cm.channel_id=m.channel_id AND cm.user_id=?2)))))");
    bind(st.get(),1,documentId);bind(st.get(),2,userId);
    return sqlite3_step(st.get())==SQLITE_ROW;
}
bool canEditDocument(sqlite3* db, std::int64_t documentId, std::int64_t userId) {
    auto st=sql(db,
        "SELECT 1 FROM attachments a WHERE a.id=?1 AND "
        "(a.owner_id=?2 OR EXISTS(SELECT 1 FROM company_projects p WHERE p.attachment_id=a.id))");
    bind(st.get(),1,documentId);bind(st.get(),2,userId);
    return sqlite3_step(st.get())==SQLITE_ROW;
}
}

void registerDocumentRoutes(crow::SimpleApp& app, Database& database) {
    CROW_ROUTE(app,"/api/files/<int>/versions").methods(crow::HTTPMethod::GET)(
        [&database](const crow::request& req,int documentId) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            if(documentId<=0)return error("Invalid document",400);
            auto db=database.connect();
            if(!canAccessDocument(db.get(),documentId,me.id))return error("Document unavailable",404);
            auto original=sql(db.get(),
                "SELECT a.filename,a.mime,a.created_at,a.byte_size,"
                "COALESCE(NULLIF(TRIM(e.first_name||' '||e.last_name),''),u.email) "
                "FROM attachments a JOIN users u ON u.id=a.owner_id "
                "LEFT JOIN employees e ON e.user_id=u.id WHERE a.id=?1");
            bind(original.get(),1,static_cast<std::int64_t>(documentId));
            if(sqlite3_step(original.get())!=SQLITE_ROW)return error("Document unavailable",404);
            crow::json::wvalue result;
            result["filename"]=column(original.get(),0);
            result["mime"]=column(original.get(),1);
            result["can_edit"]=canEditDocument(db.get(),documentId,me.id);
            crow::json::wvalue::list history;
            {
                crow::json::wvalue item;
                item["version_id"]=0;
                item["editor"]=column(original.get(),4);
                item["created_at"]=column(original.get(),2);
                item["size"]=number(original.get(),3);
                history.push_back(std::move(item));
            }
            auto versions=sql(db.get(),
                "SELECT v.id,v.created_at,v.byte_size,"
                "COALESCE(NULLIF(TRIM(e.first_name||' '||e.last_name),''),u.email) "
                "FROM attachment_versions v JOIN users u ON u.id=v.editor_id "
                "LEFT JOIN employees e ON e.user_id=u.id "
                "WHERE v.attachment_id=?1 ORDER BY v.id ASC LIMIT 200");
            bind(versions.get(),1,static_cast<std::int64_t>(documentId));
            int step=SQLITE_OK;
            std::int64_t latest=0;
            while((step=sqlite3_step(versions.get()))==SQLITE_ROW) {
                crow::json::wvalue item;
                latest=number(versions.get(),0);
                item["version_id"]=latest;
                item["created_at"]=column(versions.get(),1);
                item["size"]=number(versions.get(),2);
                item["editor"]=column(versions.get(),3);
                history.push_back(std::move(item));
            }
            if(step!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            result["current_version_id"]=latest;
            result["versions"]=std::move(history);
            return json(std::move(result));
        }catch(const std::exception& e) {
            std::cerr<<"Document history error: "<<e.what()<<'\n';
            return error("Unable to load document versions",500);
        }
    });

    CROW_ROUTE(app,"/api/files/<int>/versions").methods(crow::HTTPMethod::POST)(
        [&database](const crow::request& req,int documentId) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        if(documentId<=0)return error("Invalid document",400);
        std::string path;
        bool transaction=false;
        try {
            auto body=bodyOf(req);
            const std::string encoded=value(body,"data");
            const auto baseVersion=integer(body,"base_version_id");
            if(baseVersion<0)return error("Invalid base version",400);
            if(encoded.empty() || encoded.size()>7*1024*1024)return error("File exceeds 5 MB limit",413);
            const auto bytes=base64(encoded);
            if(bytes.empty() || bytes.size()>5*1024*1024)return error("File must be between 1 byte and 5 MB",413);
            auto db=database.connect();
            if(!canEditDocument(db.get(),documentId,me.id))
                return error("Only the owner or company project collaborators can edit this document",403);
            auto info=sql(db.get(),"SELECT mime,filename FROM attachments WHERE id=?1");
            bind(info.get(),1,static_cast<std::int64_t>(documentId));
            if(sqlite3_step(info.get())!=SQLITE_ROW)return error("Document missing",404);
            const auto mime=column(info.get(),0);
            const auto expectedMime=value(body,"mime");
            if(mime!=expectedMime)return error("Revised file format must match the original document",400);
            if(mime.rfind("audio/",0)==0 || mime.rfind("video/",0)==0 || mime.rfind("image/",0)==0)
                return error("Only document files can be revised",415);
            SessionManager sessions;
            path="data/uploads/"+sessions.generateToken()+".bin";
            std::filesystem::create_directories("data/uploads");
            {
                std::ofstream out(path,std::ios::binary);
                out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
                if(!out)throw std::runtime_error("Could not write revised document");
            }
            if(sqlite3_exec(db.get(),"BEGIN IMMEDIATE",nullptr,nullptr,nullptr)!=SQLITE_OK)
                throw std::runtime_error("Unable to lock document for update");
            transaction=true;
            auto latest=sql(db.get(),
                "SELECT COALESCE(MAX(id),0) FROM attachment_versions WHERE attachment_id=?1");
            bind(latest.get(),1,static_cast<std::int64_t>(documentId));
            if(sqlite3_step(latest.get())!=SQLITE_ROW)throw std::runtime_error("Cannot read current revision");
            if(number(latest.get(),0)!=baseVersion){
                sqlite3_exec(db.get(),"ROLLBACK",nullptr,nullptr,nullptr);
                transaction=false;
                std::filesystem::remove(path);
                return error("Another employee saved a newer version. Reload before saving.",409);
            }
            auto insert=sql(db.get(),
                "INSERT INTO attachment_versions(attachment_id,editor_id,disk_path,byte_size) "
                "VALUES(?1,?2,?3,?4)");
            bind(insert.get(),1,static_cast<std::int64_t>(documentId));
            bind(insert.get(),2,me.id);
            bind(insert.get(),3,path);
            bind(insert.get(),4,static_cast<std::int64_t>(bytes.size()));
            finish(db.get(),insert.get());
            const auto revision=sqlite3_last_insert_rowid(db.get());
            if(sqlite3_exec(db.get(),"COMMIT",nullptr,nullptr,nullptr)!=SQLITE_OK)
                throw std::runtime_error("Unable to commit document revision");
            transaction=false;
            crow::json::wvalue result;
            result["ok"]=true;result["version_id"]=revision;
            return json(std::move(result),201);
        }catch(const std::exception& e){
            // Roll back partially written revision records and remove the unsaved blob.
            if(transaction){try {auto db=database.connect();sqlite3_exec(db.get(),"ROLLBACK",nullptr,nullptr,nullptr);}catch(...){}}
            if(!path.empty())std::filesystem::remove(path);
            std::cerr<<"Document save error: "<<e.what()<<'\n';
            return error("Unable to save document revision",500);
        }
    });
}
