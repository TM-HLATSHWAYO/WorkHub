#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerMessagingRoutes(crow::SimpleApp& app, Database& database) {
    CROW_ROUTE(app,"/api/inbox")([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            auto db=database.connect();
            auto st=sql(db.get(),
                "SELECT p.id,p.email,COALESCE(NULLIF(TRIM(e.first_name || ' ' || e.last_name),''),p.email),"
                "COALESCE(m.id,0),COALESCE(m.body,''),COALESCE(m.sender_id,0),COALESCE(m.created_at,''),"
                "(SELECT COUNT(*) FROM conversations unread "
                "WHERE unread.sender_id=p.id AND unread.recipient_id=?1 "
                "AND unread.id>COALESCE((SELECT last_read_id FROM dm_reads "
                "WHERE user_id=?1 AND partner_id=p.id),0)) "
                "FROM users p LEFT JOIN employees e ON e.user_id=p.id "
                "LEFT JOIN conversations m ON m.id=(SELECT MAX(c.id) FROM conversations c "
                "WHERE (c.sender_id=p.id AND c.recipient_id=?1) "
                "OR (c.sender_id=?1 AND c.recipient_id=p.id)) "
                "WHERE p.id<>?1 AND p.status='active' "
                "ORDER BY m.id DESC,p.email LIMIT 500");
            bind(st.get(),1,me.id);
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW){
                crow::json::wvalue item;
                item["id"]=number(st.get(),0);item["email"]=column(st.get(),1);
                item["name"]=column(st.get(),2);item["last_message_id"]=number(st.get(),3);
                item["last_message"]=column(st.get(),4);item["last_sender_id"]=number(st.get(),5);
                item["last_at"]=column(st.get(),6);item["unread"]=number(st.get(),7);
                list.push_back(std::move(item));
            }
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception& e){std::cerr<<"Inbox query failed: "<<e.what()<<'\n';return error("Unable to load inbox",500);}
    });
    CROW_ROUTE(app,"/api/messages/read").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            const auto body=bodyOf(req);const auto partner=integer(body,"user_id");
            auto db=database.connect();
            if(partner<=0 || partner==me.id || !userExists(db.get(),partner))
                return error("Invalid colleague",400);
            auto st=sql(db.get(),
              "INSERT INTO dm_reads(user_id,partner_id,last_read_id) "
              "VALUES(?1,?2,COALESCE((SELECT MAX(id) FROM conversations "
              "WHERE sender_id=?2 AND recipient_id=?1),0)) "
              "ON CONFLICT(user_id,partner_id) DO UPDATE SET "
              "last_read_id=MAX(last_read_id,excluded.last_read_id)");
            bind(st.get(),1,me.id);bind(st.get(),2,partner);finish(db.get(),st.get());
            crow::json::wvalue out;out["ok"]=true;return json(std::move(out));
        }catch(const std::exception& e){std::cerr<<"Read marker failed: "<<e.what()<<'\n';return error("Could not mark messages read",500);}
    });
    // Call history is derived from private signaling metadata; no call audio/video is stored.
    CROW_ROUTE(app,"/api/people")([&database](const crow::request& req) {
        if(!actor(req).id) return error("Sign in required",401);
        try{
            auto db=database.connect();
            auto st=sql(db.get(),"SELECT u.id,u.email,e.first_name,u.role FROM users u LEFT JOIN employees e ON e.user_id=u.id WHERE u.status='active' ORDER BY e.first_name,u.email LIMIT 500");
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW) {
                crow::json::wvalue person;person["id"]=number(st.get(),0);person["email"]=column(st.get(),1);
                person["name"]=column(st.get(),2);person["role"]=column(st.get(),3);
                list.push_back(std::move(person));
            }
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception& e){return error(e.what(),500);}
    });
    CROW_ROUTE(app,"/api/channels").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto db=database.connect();
            auto st=sql(db.get(),"SELECT c.id,c.name FROM channels c JOIN channel_members m ON m.channel_id=c.id WHERE m.user_id=?1 ORDER BY c.id DESC");
            bind(st.get(),1,me.id);
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW){crow::json::wvalue c;c["id"]=number(st.get(),0);c["name"]=column(st.get(),1);list.push_back(std::move(c));}
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception& e){return error(e.what(),500);}
    });
    CROW_ROUTE(app,"/api/channels").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req)) return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto data=bodyOf(req);const auto name=clean(value(data,"name"));
            if(name.empty()||name.size()>100)return error("Group name must be 1–100 characters");
            auto db=database.connect(); auto st=sql(db.get(),"INSERT INTO channels(name,owner_id) VALUES(?1,?2)");
            bind(st.get(),1,name);bind(st.get(),2,me.id);finish(db.get(),st.get());
            const auto id=sqlite3_last_insert_rowid(db.get());
            auto m=sql(db.get(),"INSERT INTO channel_members(channel_id,user_id) VALUES(?1,?2)");
            bind(m.get(),1,id);bind(m.get(),2,me.id);finish(db.get(),m.get());
            crow::json::wvalue resp;resp["id"]=id;resp["name"]=name;return json(std::move(resp),201);
        }catch(const std::exception& e){return error(e.what(),400);}
    });
    CROW_ROUTE(app,"/api/channels/join").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto data=bodyOf(req);const auto channel=integer(data,"channel_id"),user=integer(data,"user_id");
            auto db=database.connect();
            auto own=sql(db.get(),"SELECT 1 FROM channels WHERE id=?1 AND owner_id=?2");bind(own.get(),1,channel);bind(own.get(),2,me.id);
            if(sqlite3_step(own.get())!=SQLITE_ROW)return error("Only the group owner can add members",403);
            if(!userExists(db.get(),user))return error("Employee not found",404);
            auto st=sql(db.get(),"INSERT OR IGNORE INTO channel_members(channel_id,user_id) VALUES(?1,?2)");
            bind(st.get(),1,channel);bind(st.get(),2,user);finish(db.get(),st.get());
            crow::json::wvalue out;out["ok"]=true;return json(std::move(out));
        }catch(const std::exception& e){return error(e.what());}
    });
    CROW_ROUTE(app,"/api/messages").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto db=database.connect();const auto other=std::stoll(req.url_params.get("user_id")?req.url_params.get("user_id"):"0");
            const auto channel=std::stoll(req.url_params.get("channel_id")?req.url_params.get("channel_id"):"0");
            if(channel>0 && !member(db.get(),channel,me.id))return error("Not a member",403);
            if(channel<=0 && (other<=0 || !userExists(db.get(),other)))return error("Choose an employee",400);
            const char* query=channel>0?
                "SELECT m.id,m.sender_id,m.body,m.created_at,coalesce(a.id,0),coalesce(a.filename,''),coalesce(a.mime,'') FROM conversations m LEFT JOIN attachments a ON a.id=m.attachment_id WHERE m.channel_id=?1 ORDER BY m.id DESC LIMIT 100":
                "SELECT m.id,m.sender_id,m.body,m.created_at,coalesce(a.id,0),coalesce(a.filename,''),coalesce(a.mime,'') FROM conversations m LEFT JOIN attachments a ON a.id=m.attachment_id WHERE (m.sender_id=?1 AND m.recipient_id=?2) OR (m.sender_id=?2 AND m.recipient_id=?1) ORDER BY m.id DESC LIMIT 100";
            auto st=sql(db.get(),query);
            bind(st.get(),1,channel>0?channel:me.id);if(channel<=0)bind(st.get(),2,other);
            std::vector<crow::json::wvalue> reversed;
            while(sqlite3_step(st.get())==SQLITE_ROW)reversed.push_back(messageRow(st.get()));
            crow::json::wvalue::list result;
            for(auto it=reversed.rbegin();it!=reversed.rend();++it) result.push_back(std::move(*it));
            return json(crow::json::wvalue(std::move(result)));
        }catch(const std::exception&){return error("Invalid conversation request");}
    });
    CROW_ROUTE(app,"/api/messages").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            const auto data=bodyOf(req);
            const auto other=integer(data,"user_id"),channel=integer(data,"channel_id"),file=integer(data,"file_id");
            const auto content=clean(value(data,"text"));
            if(content.size()>5000 || (content.empty() && file<=0))return error("Message must contain text or a file (up to 5000 characters)");
            if((other>0)==(channel>0))return error("Choose exactly one person or group");
            auto db=database.connect();
            if(channel>0 && !member(db.get(),channel,me.id))return error("Not a group member",403);
            if(other>0 && !userExists(db.get(),other))return error("Employee not found",404);
            if(file>0) {
                auto check=sql(db.get(),"SELECT 1 FROM attachments WHERE id=?1 AND owner_id=?2");
                bind(check.get(),1,file);bind(check.get(),2,me.id);
                if(sqlite3_step(check.get())!=SQLITE_ROW)return error("File not available",403);
            }
            auto st=sql(db.get(),"INSERT INTO conversations(sender_id,recipient_id,channel_id,body,attachment_id) VALUES(?1,?2,?3,?4,?5)");
            bind(st.get(),1,me.id);if(other>0)bind(st.get(),2,other);
            if(channel>0)bind(st.get(),3,channel);
            bind(st.get(),4,content);if(file>0)bind(st.get(),5,file);
            finish(db.get(),st.get());
            crow::json::wvalue out;out["id"]=sqlite3_last_insert_rowid(db.get());return json(std::move(out),201);
        }catch(const std::exception& e){return error(e.what());}
    });

}
