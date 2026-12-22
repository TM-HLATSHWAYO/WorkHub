#include "database.hpp"
#include "auth.hpp"
#include "session.hpp"
#include "crow.h"
#include <sqlite3.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
Statement sql(sqlite3* db, const char* query) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
    return Statement(stmt, sqlite3_finalize);
}
void bind(sqlite3_stmt* s, int n, const std::string& v) {
    if (sqlite3_bind_text(s, n, v.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
        throw std::runtime_error("Could not bind text");
}
void bind(sqlite3_stmt* s, int n, std::int64_t v) {
    if (sqlite3_bind_int64(s, n, v) != SQLITE_OK)
        throw std::runtime_error("Could not bind number");
}
void finish(sqlite3* db, sqlite3_stmt* s) {
    if (sqlite3_step(s) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
}
std::string column(sqlite3_stmt* s, int i) {
    auto p = sqlite3_column_text(s, i);
    return p ? reinterpret_cast<const char*>(p) : "";
}
std::int64_t number(sqlite3_stmt* s, int i) { return sqlite3_column_int64(s, i); }
crow::response json(crow::json::wvalue value, int status=200) {
    crow::response resp(status, value.dump());
    resp.set_header("Content-Type", "application/json; charset=utf-8");
    resp.set_header("Cache-Control", "no-store");
    resp.set_header("X-Content-Type-Options", "nosniff");
    return resp;
}
crow::response error(const std::string& message, int code=400) {
    crow::json::wvalue value; value["error"] = message;
    return json(std::move(value), code);
}
std::string value(const crow::json::rvalue& body, const char* key) {
    if (!body.has(key) || body[key].t() != crow::json::type::String) return "";
    return std::string(body[key].s());
}
std::int64_t integer(const crow::json::rvalue& body, const char* key) {
    if (!body.has(key) || body[key].t() != crow::json::type::Number) return 0;
    return body[key].i();
}
std::string clean(std::string input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = input.find_last_not_of(" \t\r\n");
    return input.substr(first,last-first+1);
}
std::string email(std::string s) {
    s=clean(s);
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});
    return s;
}
bool emailOK(const std::string& s) {
    const auto at=s.find('@'), dot=s.find('.',at==std::string::npos?0:at+1);
    return at>0 && at!=std::string::npos && dot!=std::string::npos && dot>at+1 && dot+1<s.size() && s.size()<=254;
}
crow::json::rvalue bodyOf(const crow::request& req) {
    if (req.body.size()>8*1024*1024) throw std::runtime_error("Request too large");
    auto parsed=crow::json::load(req.body);
    if (!parsed || parsed.t()!=crow::json::type::Object) throw std::runtime_error("Expected JSON object");
    return parsed;
}
bool localHost(const std::string& hostname) {
    if(hostname=="localhost" || hostname=="127.0.0.1" || hostname=="[::1]")return true;
    // Restrict HTTP access to RFC1918 LAN ranges. Public deployments require HTTPS.
    unsigned int a=0,b=0,c=0,d=0;
    char trailing=0;
    if(std::sscanf(hostname.c_str(),"%u.%u.%u.%u%c",&a,&b,&c,&d,&trailing)!=4)
        return false;
    if(a>255||b>255||c>255||d>255)return false;
    return (a==10)||(a==172&&b>=16&&b<=31)||(a==192&&b==168);
}
bool sameOrigin(const crow::request& req) {
    if(req.get_header_value("X-WorkHub-Request")!="1")return false;
    const std::string host=req.get_header_value("Host");
    const std::string origin=req.get_header_value("Origin");
    if(host.empty() || origin.empty() ||
       host.find_first_of("/\\@ \r\n\t")!=std::string::npos)return false;

    // Explicit HTTPS reverse-proxy host is a separate permitted exact origin.
    const char* configured=std::getenv("WORKHUB_PUBLIC_ORIGIN");
    if(configured && *configured) {
        const std::string expected(configured);
        if(expected.size()>8 && expected.rfind("https://",0)==0 &&
           expected.find_first_of("/\\@ \r\n\t",8)==std::string::npos &&
           origin==expected && host==expected.substr(8))return true;
    }

    // Otherwise allow only the loopback or private LAN address on the configured port.
    const auto colon=host.rfind(':');
    if(colon==std::string::npos || host.substr(colon+1)!="18080")return false;
    if(!localHost(host.substr(0,colon)))return false;
    return origin=="http://"+host;
}
std::string cookie(const crow::request& req) {
    const std::string h=req.get_header_value("Cookie");
    const std::string key="workhub_session=";
    auto start=h.find(key);
    if (start==std::string::npos || (start>0 && h[start-1]!=' ' && h[start-1]!=';')) return "";
    start+=key.size();
    auto end=h.find(';',start);
    return h.substr(start,end==std::string::npos?std::string::npos:end-start);
}
struct Actor { std::int64_t id=0; std::string email, role; };
Actor actor(const crow::request& req) {
    const auto token=cookie(req);
    if (token.empty()) return {};
    SessionManager sessions; UserSession s; std::string failure;
    if (!sessions.validateSession(token,s,failure)) return {};
    return {s.userId,s.email,s.role};
}
std::string cookieHeader(const std::string& token, int maxAge) {
    return "workhub_session="+token+"; Path=/; HttpOnly; SameSite=Strict; Max-Age="+std::to_string(maxAge);
}
void setup(Database& database) {
    auto db=database.connect();
    const char* statements=R"SQL(
CREATE TABLE IF NOT EXISTS channels (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 name TEXT NOT NULL, owner_id INTEGER NOT NULL REFERENCES users(id),
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS channel_members (
 channel_id INTEGER NOT NULL REFERENCES channels(id) ON DELETE CASCADE,
 user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
 PRIMARY KEY(channel_id,user_id)
);
CREATE TABLE IF NOT EXISTS attachments (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 owner_id INTEGER NOT NULL REFERENCES users(id),
 filename TEXT NOT NULL, mime TEXT NOT NULL, disk_path TEXT NOT NULL,
 byte_size INTEGER NOT NULL, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS conversations (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 sender_id INTEGER NOT NULL REFERENCES users(id),
 recipient_id INTEGER REFERENCES users(id),
 channel_id INTEGER REFERENCES channels(id),
 body TEXT NOT NULL DEFAULT '',
 attachment_id INTEGER REFERENCES attachments(id),
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
 CHECK ((recipient_id IS NOT NULL) <> (channel_id IS NOT NULL))
);
CREATE INDEX IF NOT EXISTS idx_conversation_dm ON conversations(sender_id,recipient_id,id);
CREATE INDEX IF NOT EXISTS idx_conversation_channel ON conversations(channel_id,id);
CREATE TABLE IF NOT EXISTS call_signals (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 channel_id INTEGER NOT NULL REFERENCES channels(id) ON DELETE CASCADE,
 sender_id INTEGER NOT NULL REFERENCES users(id),
 recipient_id INTEGER REFERENCES users(id),
 kind TEXT NOT NULL,
 payload TEXT NOT NULL DEFAULT '',
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_call_signals ON call_signals(channel_id,id);
CREATE TABLE IF NOT EXISTS dm_reads (
 user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
 partner_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
 last_read_id INTEGER NOT NULL DEFAULT 0,
 PRIMARY KEY(user_id,partner_id)
);
CREATE TABLE IF NOT EXISTS direct_call_signals (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 call_id TEXT NOT NULL,
 sender_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
 recipient_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
 kind TEXT NOT NULL CHECK(kind IN ('invite','accept','offer','answer','ice','leave','decline','connected')),
 payload TEXT NOT NULL DEFAULT '',
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_direct_signal_lookup
 ON direct_call_signals(recipient_id,call_id,id);
CREATE TABLE IF NOT EXISTS direct_call_connections (
 call_id TEXT PRIMARY KEY,
 connected_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
)SQL";
    char* e=nullptr;int result=sqlite3_exec(db.get(),statements,nullptr,nullptr,&e);
    if(result!=SQLITE_OK) {std::string msg=e?e:"schema error";sqlite3_free(e);throw std::runtime_error(msg);}
}
bool userExists(sqlite3* db, std::int64_t id) {
    auto st=sql(db,"SELECT 1 FROM users WHERE id=?1 AND status='active'");
    bind(st.get(),1,id);return sqlite3_step(st.get())==SQLITE_ROW;
}
bool member(sqlite3* db, std::int64_t channelId, std::int64_t userId) {
    auto st=sql(db,"SELECT 1 FROM channel_members WHERE channel_id=?1 AND user_id=?2");
    bind(st.get(),1,channelId);bind(st.get(),2,userId);
    return sqlite3_step(st.get())==SQLITE_ROW;
}
crow::json::wvalue messageRow(sqlite3_stmt* st) {
    crow::json::wvalue item;
    item["id"]=number(st,0);
    item["sender_id"]=number(st,1);
    item["body"]=column(st,2);
    item["created_at"]=column(st,3);
    item["file_id"]=number(st,4);
    item["filename"]=column(st,5);
    item["mime"]=column(st,6);
    return item;
}
std::vector<unsigned char> base64(const std::string& input) {
    static const std::string alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if(input.empty() || input.size()%4!=0) throw std::runtime_error("Invalid base64");
    std::vector<unsigned char> out;out.reserve(input.size()*3/4);
    int bits=0,buffer=0;bool padding=false;
    for(char c:input) {
        if(c=='=') {padding=true;continue;}
        if(padding) throw std::runtime_error("Invalid base64 padding");
        auto i=alphabet.find(c);
        if(i==std::string::npos) throw std::runtime_error("Invalid base64 character");
        buffer=(buffer<<6)|static_cast<int>(i);bits+=6;
        if(bits>=8){bits-=8;out.push_back(static_cast<unsigned char>((buffer>>bits)&255));}
    }
    return out;
}
}

void registerCollaborationRoutes(crow::SimpleApp& app, Database& database) {
    setup(database);
    CROW_ROUTE(app,"/api/auth/register").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req)) return error("Invalid request origin",403);
        try {
            auto data=bodyOf(req);
            const auto fullName=clean(value(data,"name"));
            const auto mail=email(value(data,"email"));
            const auto password=value(data,"password");
            if(fullName.size()<2 || fullName.size()>120 || !emailOK(mail) || password.size()<12 || password.size()>128)
                return error("Enter your name, a valid email and a password of 12–128 characters");
            auto db=database.connect();
            // Only report a duplicate when a matching account actually exists.
            {
                auto existing=sql(db.get(),"SELECT 1 FROM users WHERE email = ?1 COLLATE NOCASE LIMIT 1");
                bind(existing.get(),1,mail);
                const int result=sqlite3_step(existing.get());
                if(result==SQLITE_ROW) return error("An account with this email already exists. Please sign in.",409);
                if(result!=SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.get()));
            }

            std::string hash,hashError;
            if(!Auth::hashPassword(password,hash,hashError)) return error(hashError);
            if(hash.empty()) {
                std::cerr << "WorkHub registration: password hashing returned an empty hash.\n";
                return error("Password hashing failed. Please try again.",500);
            }
            std::int64_t id=0;
            // Commit both rows together. A failed employee insert must not leave an orphan login.
            const int begin=sqlite3_exec(db.get(),"BEGIN IMMEDIATE",nullptr,nullptr,nullptr);
            if(begin!=SQLITE_OK) throw std::runtime_error(std::string("Unable to start account transaction: ")+sqlite3_errmsg(db.get()));
            try {
                {
                    // Named parameters and explicit binding make failed bindings impossible to miss.
                    auto st=sql(db.get(),"INSERT INTO users(email,password_hash,role,status) "
                                           "VALUES(:email,:password_hash,'employee','active')");
                    const int emailIndex=sqlite3_bind_parameter_index(st.get(),":email");
                    const int hashIndex=sqlite3_bind_parameter_index(st.get(),":password_hash");
                    if(emailIndex==0 || hashIndex==0 || sqlite3_bind_parameter_count(st.get())!=2)
                        throw std::runtime_error("Registration SQL parameter mismatch");
                    const int emailBind=sqlite3_bind_text(st.get(),emailIndex,mail.c_str(),
                        static_cast<int>(mail.size()),SQLITE_TRANSIENT);
                    const int hashBind=sqlite3_bind_text(st.get(),hashIndex,hash.c_str(),
                        static_cast<int>(hash.size()),SQLITE_TRANSIENT);
                    if(emailBind!=SQLITE_OK || hashBind!=SQLITE_OK)
                        throw std::runtime_error(std::string("SQLite password/email binding failed: ")+sqlite3_errmsg(db.get()));
                    // Do not log password hashes or expanded SQL.
                    const int result=sqlite3_step(st.get());
                    if(result!=SQLITE_DONE) {
                        const int extended=sqlite3_extended_errcode(db.get());
                        if(extended==SQLITE_CONSTRAINT_UNIQUE || extended==SQLITE_CONSTRAINT_PRIMARYKEY)
                            throw std::invalid_argument("An account with this email already exists. Please sign in.");
                        throw std::runtime_error(std::string("SQLite users insert failed: ")+sqlite3_errmsg(db.get()));
                    }
                }
                id=sqlite3_last_insert_rowid(db.get());
                const auto split=fullName.find(' ');
                const auto first=split==std::string::npos?fullName:fullName.substr(0,split);
                const auto last=split==std::string::npos?std::string(""):clean(fullName.substr(split+1));
                {
                    auto st=sql(db.get(),"INSERT INTO employees(user_id,first_name,last_name,employment_status) VALUES(?1,?2,?3,'active')");
                    bind(st.get(),1,id);bind(st.get(),2,first);bind(st.get(),3,last);
                    finish(db.get(),st.get());
                }
                if(sqlite3_exec(db.get(),"COMMIT",nullptr,nullptr,nullptr)!=SQLITE_OK)
                    throw std::runtime_error(std::string("SQLite commit failed: ")+sqlite3_errmsg(db.get()));
            } catch(const std::exception& exception) {
                sqlite3_exec(db.get(),"ROLLBACK",nullptr,nullptr,nullptr);
                if(dynamic_cast<const std::invalid_argument*>(&exception))
                    return error(exception.what(),409);
                std::cerr << "WorkHub registration error (" << database.path() << "): " << exception.what() << '\n';
                return error("Account could not be created. Check WorkHub server output for the database error.",500);
            }

            SessionManager sessions;const auto token=sessions.generateToken();std::string reason;
            if(!sessions.createSession(id,token,reason)) {
                std::cerr << "WorkHub registration session error: " << reason << '\n';
                return error("Account created. Please use Sign in to continue.",500);
            }
            crow::json::wvalue result;result["id"]=id;result["name"]=fullName;
            auto resp=json(std::move(result),201);
            resp.set_header("Set-Cookie",cookieHeader(token,604800));
            return resp;
        } catch(const std::exception& exception) {
            std::cerr << "WorkHub registration request failed: " << exception.what() << '\n';
            return error("Unable to complete registration. Check the server output.",500);
        }
    });
    CROW_ROUTE(app,"/api/auth/login").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req)) return error("Invalid request origin",403);
        try {
            auto data=bodyOf(req);const auto mail=email(value(data,"email"));
            const auto password=value(data,"password");
            auto db=database.connect();
            auto st=sql(db.get(),"SELECT id,password_hash,status FROM users WHERE email=?1");
            bind(st.get(),1,mail);
            if(sqlite3_step(st.get())!=SQLITE_ROW) return error("Invalid email or password",401);
            const auto id=number(st.get(),0);const auto hash=column(st.get(),1);const auto status=column(st.get(),2);
            if(status!="active" || !Auth::verifyPassword(password,hash)) return error("Invalid email or password",401);
            SessionManager sessions;const auto token=sessions.generateToken();std::string reason;
            if(!sessions.createSession(id,token,reason)) return error("Unable to start session",500);
            crow::json::wvalue result;result["id"]=id;
            auto resp=json(std::move(result));resp.set_header("Set-Cookie",cookieHeader(token,604800));return resp;
        }catch(const std::exception& e){return error(e.what(),400);}
    });
    CROW_ROUTE(app,"/api/auth/logout").methods(crow::HTTPMethod::POST)([](const crow::request& req) {
        if(!sameOrigin(req)) return error("Invalid request origin",403);
        const auto token=cookie(req);std::string reason;
        if(!token.empty()){SessionManager manager;manager.destroySession(token,reason);}
        crow::json::wvalue result;result["ok"]=true;
        auto resp=json(std::move(result));resp.set_header("Set-Cookie",cookieHeader("",0));return resp;
    });
    CROW_ROUTE(app,"/api/me")([](const crow::request& req) {
        const auto me=actor(req);if(!me.id) return error("Sign in required",401);
        crow::json::wvalue result;result["id"]=me.id;result["email"]=me.email;result["role"]=me.role;return json(std::move(result));
    });
    // Inbox contains the latest direct message with each colleague and the unread count.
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
    CROW_ROUTE(app,"/api/files").methods(crow::HTTPMethod::POST)([&database](const crow::request& req) {
        if(!sameOrigin(req))return error("Invalid request origin",403);
        const auto me=actor(req);if(!me.id)return error("Sign in required",401);
        try{
            auto data=bodyOf(req);const auto filename=clean(value(data,"name")),mime=value(data,"mime"),encoded=value(data,"data");
            if(filename.empty() || filename.size()>150 || filename.find('/')!=std::string::npos || filename.find('\\')!=std::string::npos)
                return error("Invalid filename");
            const std::vector<std::string> types={"application/pdf","image/png","image/jpeg","image/webp","audio/webm","audio/ogg","audio/mp4","video/mp4","video/webm","text/plain"};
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
               "SELECT a.disk_path,a.mime,a.filename FROM attachments a WHERE a.id=?1 AND "
               "(a.owner_id=?2 OR EXISTS (SELECT 1 FROM conversations m "
               "WHERE m.attachment_id=a.id AND (m.recipient_id=?2 OR "
               "(m.channel_id IS NOT NULL AND EXISTS (SELECT 1 FROM channel_members cm "
               "WHERE cm.channel_id=m.channel_id AND cm.user_id=?2)))))");
            bind(st.get(),1,static_cast<std::int64_t>(fileId));bind(st.get(),2,me.id);
            if(sqlite3_step(st.get())!=SQLITE_ROW)return error("File not found or access denied",404);
            const auto path=column(st.get(),0);
            const auto mime=column(st.get(),1);
            const auto filename=column(st.get(),2);
            const std::vector<std::string> allowed={
                "application/pdf","text/plain","image/png","image/jpeg","image/webp",
                "audio/webm","audio/ogg","audio/mp4","video/mp4","video/webm"};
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
            if(kind!="join"&&kind!="leave"&&kind!="offer"&&kind!="answer"&&kind!="ice")return error("Unsupported call signal");
            if(payload.size()>32000)return error("Call signal too large");
            auto db=database.connect();if(!member(db.get(),channel,me.id))return error("Not a group member",403);
            if(recipient>0&&!member(db.get(),channel,recipient))return error("Recipient is not in group",403);
            auto st=sql(db.get(),"INSERT INTO call_signals(channel_id,sender_id,recipient_id,kind,payload) VALUES(?1,?2,?3,?4,?5)");
            bind(st.get(),1,channel);bind(st.get(),2,me.id);if(recipient>0)bind(st.get(),3,recipient);bind(st.get(),4,kind);bind(st.get(),5,payload);finish(db.get(),st.get());
            crow::json::wvalue out;out["id"]=sqlite3_last_insert_rowid(db.get());return json(std::move(out),201);
        }catch(const std::exception& e){return error(e.what());}
    });
}
