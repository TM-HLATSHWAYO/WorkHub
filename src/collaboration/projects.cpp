#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerProjectRoutes(crow::SimpleApp& app, Database& database) {
    CROW_ROUTE(app,"/api/projects").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            auto db=database.connect();
            auto st=sql(db.get(),
                "SELECT p.id,p.title,p.description,p.created_at,p.owner_id,"
                "u.email,COALESCE(NULLIF(TRIM(e.first_name||' '||e.last_name),''),u.email),"
                "COALESCE(a.id,0),COALESCE(a.filename,''),COALESCE(a.mime,''),COALESCE(a.byte_size,0) "
                "FROM company_projects p JOIN users u ON u.id=p.owner_id "
                "LEFT JOIN employees e ON e.user_id=p.owner_id "
                "LEFT JOIN attachments a ON a.id=p.attachment_id "
                "ORDER BY p.id DESC LIMIT 200");
            crow::json::wvalue::list result;
            int rc=SQLITE_OK;
            while((rc=sqlite3_step(st.get()))==SQLITE_ROW) {
                crow::json::wvalue project;
                project["id"]=number(st.get(),0);
                project["title"]=column(st.get(),1);
                project["description"]=column(st.get(),2);
                project["created_at"]=column(st.get(),3);
                project["owner_id"]=number(st.get(),4);
                project["uploaded_by"]=column(st.get(),6);
                project["file_id"]=number(st.get(),7);
                project["filename"]=column(st.get(),8);
                project["mime"]=column(st.get(),9);
                project["size"]=number(st.get(),10);
                result.push_back(std::move(project));
            }
            if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            return json(crow::json::wvalue(std::move(result)));
        } catch(const std::exception& e) {
            std::cerr<<"Projects list failed: "<<e.what()<<'\n';
            return error("Could not load company projects",500);
        }
    });
    CROW_ROUTE(app,"/api/projects").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            const auto body=bodyOf(req);
            const auto title=clean(value(body,"title"));
            const auto description=clean(value(body,"description"));
            const auto fileId=integer(body,"file_id");
            if(title.empty() || title.size()>120 || description.size()>2000)
                return error("Enter a project name (up to 120 characters) and a description of up to 2000 characters");
            if(fileId<0)return error("Invalid attachment",400);
            auto db=database.connect();
            if(fileId>0) {
                auto check=sql(db.get(),"SELECT 1 FROM attachments WHERE id=?1 AND owner_id=?2");
                bind(check.get(),1,fileId);bind(check.get(),2,me.id);
                if(sqlite3_step(check.get())!=SQLITE_ROW)
                    return error("Upload the project attachment from your own account first",403);
            }
            auto insert=sql(db.get(),
                "INSERT INTO company_projects(title,description,owner_id,attachment_id) "
                "VALUES(?1,?2,?3,?4)");
            bind(insert.get(),1,title);bind(insert.get(),2,description);bind(insert.get(),3,me.id);
            if(fileId>0)bind(insert.get(),4,fileId);
            finish(db.get(),insert.get());
            crow::json::wvalue result;
            result["id"]=sqlite3_last_insert_rowid(db.get());
            result["ok"]=true;
            return json(std::move(result),201);
        } catch(const std::exception& e) {
            std::cerr<<"Project creation failed: "<<e.what()<<'\n';
            return error("Unable to upload project",500);
        }
    });
}
