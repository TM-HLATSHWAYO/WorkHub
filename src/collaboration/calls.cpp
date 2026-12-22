#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerCallRoutes(crow::SimpleApp& app, Database& database) {
    CROW_ROUTE(app,"/api/call/history")([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            auto db=database.connect();
            auto st=sql(db.get(),
                "SELECT invite.call_id,invite.sender_id,invite.recipient_id,invite.created_at,"
                "p.email,COALESCE(NULLIF(TRIM(e.first_name || ' ' || e.last_name),''),p.email),"
                "(SELECT connected_at FROM direct_call_connections x WHERE x.call_id=invite.call_id),"
                "(SELECT MAX(x.created_at) FROM direct_call_signals x WHERE x.call_id=invite.call_id AND x.kind IN ('leave','decline')),"
                "(SELECT MAX(x.kind) FROM direct_call_signals x WHERE x.call_id=invite.call_id AND x.kind='decline'),"
                "(SELECT MAX(x.kind) FROM direct_call_signals x WHERE x.call_id=invite.call_id AND x.kind='accept'),"
                "invite.payload "
                "FROM direct_call_signals invite "
                "JOIN users p ON p.id=CASE WHEN invite.sender_id=?1 THEN invite.recipient_id ELSE invite.sender_id END "
                "LEFT JOIN employees e ON e.user_id=p.id "
                "WHERE invite.kind='invite' AND (invite.sender_id=?1 OR invite.recipient_id=?1) "
                "ORDER BY invite.id DESC LIMIT 100");
            bind(st.get(),1,me.id);
            crow::json::wvalue::list items;
            int rc=SQLITE_OK;
            while((rc=sqlite3_step(st.get()))==SQLITE_ROW){
                const auto started=column(st.get(),6),ended=column(st.get(),7);
                const bool accepted=!column(st.get(),9).empty();
                const bool declined=!column(st.get(),8).empty();
                std::string state="ringing";
                if(!started.empty())state=ended.empty()?"connected":"completed";
                else if(declined)state="declined";
                else if(!ended.empty())state="cancelled";
                else if(!accepted && sqlite3_column_type(st.get(),3)!=SQLITE_NULL) {
                    // No response in 2 minutes is a missed call.
                    // Compare directly in the same database to avoid local clock differences.
                    auto age=sql(db.get(),"SELECT created_at<=datetime('now','-2 minutes') FROM direct_call_signals WHERE call_id=?1 AND kind='invite' LIMIT 1");
                    bind(age.get(),1,column(st.get(),0));
                    if(sqlite3_step(age.get())==SQLITE_ROW && number(age.get(),0))state="missed";
                } else if(accepted)state="connecting";
                std::int64_t seconds=0;
                if(!started.empty()){
                    auto duration=sql(db.get(),"SELECT MAX(0,strftime('%s',COALESCE(?2,CURRENT_TIMESTAMP))-strftime('%s',?1))");
                    bind(duration.get(),1,started);bind(duration.get(),2,ended);
                    if(sqlite3_step(duration.get())==SQLITE_ROW)seconds=number(duration.get(),0);
                }
                crow::json::wvalue item;
                item["call_id"]=column(st.get(),0);
                item["direction"]=number(st.get(),1)==me.id?"outgoing":"incoming";
                item["user_id"]=number(st.get(),1)==me.id?number(st.get(),2):number(st.get(),1);
                item["name"]=column(st.get(),5);
                item["started_at"]=column(st.get(),3);
                item["status"]=state;item["duration_seconds"]=seconds;
                item["type"]=column(st.get(),10)=="video"?"video":"audio";
                items.push_back(std::move(item));
            }
            if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            // Include group-call sessions joined by this employee.
            auto groups=sql(db.get(),
                "SELECT c.name,s.channel_id,s.created_at,"
                "(SELECT MIN(x.created_at) FROM call_signals x "
                " WHERE x.channel_id=s.channel_id AND x.sender_id=s.sender_id "
                " AND x.kind='leave' AND x.id>s.id) "
                "FROM call_signals s JOIN channels c ON c.id=s.channel_id "
                "WHERE s.kind='join' AND s.sender_id=?1 ORDER BY s.id DESC LIMIT 100");
            bind(groups.get(),1,me.id);
            int grc=SQLITE_OK;
            while((grc=sqlite3_step(groups.get()))==SQLITE_ROW){
                const auto joined=column(groups.get(),2),left=column(groups.get(),3);
                std::int64_t seconds=0;
                auto duration=sql(db.get(),
                    "SELECT MAX(0,strftime('%s',COALESCE(?2,CURRENT_TIMESTAMP))-strftime('%s',?1))");
                bind(duration.get(),1,joined);bind(duration.get(),2,left);
                if(sqlite3_step(duration.get())==SQLITE_ROW)seconds=number(duration.get(),0);
                crow::json::wvalue item;
                item["call_id"]="group-"+std::to_string(number(groups.get(),1))+"-"+joined;
                item["direction"]="group";
                item["user_id"]=0;
                item["name"]=column(groups.get(),0);
                item["started_at"]=joined;
                item["status"]=left.empty()?"joined":"completed";
                item["duration_seconds"]=seconds;
                item["type"]="group";
                items.push_back(std::move(item));
            }
            if(grc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            return json(crow::json::wvalue(std::move(items)));
        }catch(const std::exception& e){
            std::cerr<<"Call history failed: "<<e.what()<<'\n';
            return error("Unable to load call history",500);
        }
    });
    // One-to-one call invitations. Recipient must actively accept camera/microphone access.
    // Transient in-call controls are kept separate from WebRTC's legacy signal kinds.
    CROW_ROUTE(app,"/api/call/direct/events").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            const auto partner=std::stoll(req.url_params.get("user_id")?req.url_params.get("user_id"):"0");
            const auto after=std::stoll(req.url_params.get("after")?req.url_params.get("after"):"0");
            const std::string callId=req.url_params.get("call_id")?req.url_params.get("call_id"):"";
            if(partner<=0||partner==me.id||after<0||callId.size()<16||callId.size()>100)
                return error("Invalid call",400);
            auto db=database.connect();
            auto authorized=sql(db.get(),"SELECT 1 FROM direct_call_signals WHERE call_id=?1 AND kind='invite' "
                "AND ((sender_id=?2 AND recipient_id=?3) OR (sender_id=?3 AND recipient_id=?2)) LIMIT 1");
            bind(authorized.get(),1,callId);bind(authorized.get(),2,me.id);bind(authorized.get(),3,partner);
            if(sqlite3_step(authorized.get())!=SQLITE_ROW)return error("Call not found",404);
            auto st=sql(db.get(),"SELECT id,sender_id,kind,payload FROM direct_call_events "
                "WHERE call_id=?1 AND sender_id=?2 AND recipient_id=?3 AND id>?4 ORDER BY id LIMIT 100");
            bind(st.get(),1,callId);bind(st.get(),2,partner);bind(st.get(),3,me.id);bind(st.get(),4,after);
            crow::json::wvalue::list events;
            int step=SQLITE_OK;
            while((step=sqlite3_step(st.get()))==SQLITE_ROW) {
                crow::json::wvalue item;
                item["id"]=number(st.get(),0);item["from"]=number(st.get(),1);
                item["kind"]=column(st.get(),2);item["payload"]=column(st.get(),3);
                events.push_back(std::move(item));
            }
            if(step!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(db.get()));
            return json(crow::json::wvalue(std::move(events)));
        }catch(const std::exception&){return error("Invalid call request",400);}
    });
    CROW_ROUTE(app,"/api/call/direct/events").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            const auto body=bodyOf(req);
            const auto partner=integer(body,"user_id"),callId=value(body,"call_id");
            const auto kind=value(body,"kind"),payload=value(body,"payload");
            if(partner<=0||partner==me.id||callId.size()<16||callId.size()>100||
               (kind!="hand"&&kind!="screen"&&kind!="file")||payload.size()>1000)
                return error("Invalid call event",400);
            if((kind=="hand"||kind=="screen") && payload!="up" && payload!="down")
                return error("Invalid call state",400);
            auto db=database.connect();
            auto authorized=sql(db.get(),"SELECT 1 FROM direct_call_signals WHERE call_id=?1 AND kind='invite' "
                "AND ((sender_id=?2 AND recipient_id=?3) OR (sender_id=?3 AND recipient_id=?2)) LIMIT 1");
            bind(authorized.get(),1,callId);bind(authorized.get(),2,me.id);bind(authorized.get(),3,partner);
            if(sqlite3_step(authorized.get())!=SQLITE_ROW)return error("Call not found",404);
            if(kind=="file"){
                auto file=crow::json::load(payload);
                if(!file||!file.has("id")||file["id"].t()!=crow::json::type::Number)
                    return error("Invalid file event",400);
                const auto fileId=file["id"].i();
                auto permitted=sql(db.get(),"SELECT 1 FROM conversations WHERE sender_id=?1 AND recipient_id=?2 "
                    "AND attachment_id=?3 LIMIT 1");
                bind(permitted.get(),1,me.id);bind(permitted.get(),2,partner);bind(permitted.get(),3,fileId);
                if(fileId<=0||sqlite3_step(permitted.get())!=SQLITE_ROW)
                    return error("File must be shared in this conversation first",403);
            }
            auto st=sql(db.get(),"INSERT INTO direct_call_events(call_id,sender_id,recipient_id,kind,payload) "
                "VALUES(?1,?2,?3,?4,?5)");
            bind(st.get(),1,callId);bind(st.get(),2,me.id);bind(st.get(),3,partner);
            bind(st.get(),4,kind);bind(st.get(),5,payload);finish(db.get(),st.get());
            crow::json::wvalue out;out["id"]=sqlite3_last_insert_rowid(db.get());
            return json(std::move(out),201);
        }catch(const std::exception& e){
            std::cerr<<"Call event error: "<<e.what()<<'\n';
            return error("Unable to save call event",500);
        }
    });
    CROW_ROUTE(app,"/api/call/direct/invites")([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try {
            auto db=database.connect();
            auto st=sql(db.get(),
                "SELECT s.call_id,s.sender_id,COALESCE(NULLIF(TRIM(e.first_name || ' ' || e.last_name),''),u.email),s.id "
                "FROM direct_call_signals s "
                "JOIN users u ON u.id=s.sender_id AND u.status='active' "
                "LEFT JOIN employees e ON e.user_id=u.id "
                "WHERE s.recipient_id=?1 AND s.kind='invite' "
                "AND s.created_at>datetime('now','-2 minutes') "
                "AND NOT EXISTS (SELECT 1 FROM direct_call_signals x WHERE x.call_id=s.call_id "
                "AND x.kind IN ('leave','decline')) "
                "ORDER BY s.id DESC LIMIT 10");
            bind(st.get(),1,me.id);
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW){
                crow::json::wvalue item;
                item["call_id"]=column(st.get(),0);item["from"]=number(st.get(),1);
                item["name"]=column(st.get(),2);list.push_back(std::move(item));
            }
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception& e){std::cerr<<"Call invites failed: "<<e.what()<<'\n';return error("Unable to load call invitations",500);}
    });
    CROW_ROUTE(app,"/api/call/direct/signals").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            const auto partner=std::stoll(req.url_params.get("user_id")?req.url_params.get("user_id"):"0");
            const auto after=std::stoll(req.url_params.get("after")?req.url_params.get("after"):"0");
            const std::string callId=req.url_params.get("call_id")?req.url_params.get("call_id"):"";
            auto db=database.connect();
            if(partner<=0 || partner==me.id || callId.size()<16 || callId.size()>100 || !userExists(db.get(),partner))
                return error("Invalid call",400);
            auto st=sql(db.get(),
                "SELECT id,sender_id,kind,payload FROM direct_call_signals "
                "WHERE call_id=?1 AND sender_id=?2 AND recipient_id=?3 "
                "AND id>?4 ORDER BY id LIMIT 100");
            bind(st.get(),1,callId);bind(st.get(),2,partner);bind(st.get(),3,me.id);
            bind(st.get(),4,after);
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW){
                crow::json::wvalue item;item["id"]=number(st.get(),0);item["from"]=number(st.get(),1);
                item["kind"]=column(st.get(),2);item["payload"]=column(st.get(),3);
                list.push_back(std::move(item));
            }
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception&){return error("Invalid call request",400);}
    });
    CROW_ROUTE(app,"/api/call/direct/signals").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            const auto body=bodyOf(req);
            const auto partner=integer(body,"user_id");
            const auto callId=value(body,"call_id"),kind=value(body,"kind"),payload=value(body,"payload");
            if(partner<=0 || partner==me.id || callId.size()<16 || callId.size()>100 ||
                (kind!="invite" && kind!="accept" && kind!="offer" && kind!="answer" &&
                 kind!="ice" && kind!="leave" && kind!="decline" && kind!="connected") || payload.size()>32000)
                return error("Invalid call signal",400);
            auto db=database.connect();
            if(!userExists(db.get(),partner))return error("Colleague is not available",404);
            if(kind!="invite"){
                auto exists=sql(db.get(),
                    "SELECT 1 FROM direct_call_signals WHERE call_id=?1 AND kind='invite' "
                    "AND ((sender_id=?2 AND recipient_id=?3) OR (sender_id=?3 AND recipient_id=?2)) "
                    "LIMIT 1");
                bind(exists.get(),1,callId);bind(exists.get(),2,me.id);bind(exists.get(),3,partner);
                if(sqlite3_step(exists.get())!=SQLITE_ROW)return error("Call invitation not found",404);
            }
            if(kind=="connected"){
                auto connected=sql(db.get(),
                    "INSERT OR IGNORE INTO direct_call_connections(call_id) VALUES(?1)");
                bind(connected.get(),1,callId);finish(db.get(),connected.get());
                crow::json::wvalue out;out["ok"]=true;
                return json(std::move(out),201);
            }
            auto st=sql(db.get(),
                "INSERT INTO direct_call_signals(call_id,sender_id,recipient_id,kind,payload) "
                "VALUES(?1,?2,?3,?4,?5)");
            bind(st.get(),1,callId);bind(st.get(),2,me.id);bind(st.get(),3,partner);
            bind(st.get(),4,kind);bind(st.get(),5,payload);finish(db.get(),st.get());
            crow::json::wvalue out;out["id"]=sqlite3_last_insert_rowid(db.get());
            return json(std::move(out),201);
        }catch(const std::exception& e){std::cerr<<"Call signaling error: "<<e.what()<<'\n';return error("Call signaling unavailable",500);}
    });
    CROW_ROUTE(app,"/api/call/signals").methods(crow::HTTPMethod::GET)([&database](const crow::request& req) {
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            const auto channel=std::stoll(req.url_params.get("channel_id")?req.url_params.get("channel_id"):"0");
            const auto after=std::stoll(req.url_params.get("after")?req.url_params.get("after"):"0");
            auto db=database.connect();
            if(!member(db.get(),channel,me.id))return error("Not a group member",403);
            auto st=sql(db.get(),"SELECT id,sender_id,kind,payload FROM call_signals WHERE channel_id=?1 AND id>?2 AND sender_id<>?3 AND (recipient_id IS NULL OR recipient_id=?3) ORDER BY id LIMIT 100");
            bind(st.get(),1,channel);bind(st.get(),2,after);bind(st.get(),3,me.id);
            crow::json::wvalue::list list;
            while(sqlite3_step(st.get())==SQLITE_ROW){crow::json::wvalue row;row["id"]=number(st.get(),0);row["from"]=number(st.get(),1);row["kind"]=column(st.get(),2);row["payload"]=column(st.get(),3);list.push_back(std::move(row));}
            return json(crow::json::wvalue(std::move(list)));
        }catch(const std::exception&){return error("Invalid call request");}
    });
    CROW_ROUTE(app,"/api/call/signals").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto data=bodyOf(req);const auto channel=integer(data,"channel_id"),recipient=integer(data,"to");
            const auto kind=value(data,"kind"),payload=value(data,"payload");
            if(kind!="join"&&kind!="leave"&&kind!="offer"&&kind!="answer"&&kind!="ice"&&
               kind!="hand"&&kind!="screen"&&kind!="file")return error("Unsupported call signal");
            if((kind=="hand"||kind=="screen") && payload!="up" && payload!="down")
                return error("Invalid call state",400);
            if(payload.size()>32000)return error("Call signal too large");
            auto db=database.connect();if(!member(db.get(),channel,me.id))return error("Not a group member",403);
            if(recipient>0&&!member(db.get(),channel,recipient))return error("Recipient is not in group",403);
            if(kind=="file"){
                auto file=crow::json::load(payload);
                if(!file||!file.has("id")||file["id"].t()!=crow::json::type::Number)
                    return error("Invalid file event",400);
                const auto fileId=file["id"].i();
                auto permitted=sql(db.get(),"SELECT 1 FROM conversations WHERE sender_id=?1 AND channel_id=?2 "
                    "AND attachment_id=?3 LIMIT 1");
                bind(permitted.get(),1,me.id);bind(permitted.get(),2,channel);bind(permitted.get(),3,fileId);
                if(fileId<=0||sqlite3_step(permitted.get())!=SQLITE_ROW)
                    return error("File must be shared with this group first",403);
            }
            auto st=sql(db.get(),"INSERT INTO call_signals(channel_id,sender_id,recipient_id,kind,payload) VALUES(?1,?2,?3,?4,?5)");
            bind(st.get(),1,channel);bind(st.get(),2,me.id);if(recipient>0)bind(st.get(),3,recipient);bind(st.get(),4,kind);bind(st.get(),5,payload);finish(db.get(),st.get());
            crow::json::wvalue out;out["id"]=sqlite3_last_insert_rowid(db.get());return json(std::move(out),201);
        }catch(const std::exception& e){return error(e.what());}
    });
}
