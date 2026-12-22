#pragma once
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

namespace workhub::collaboration {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
inline Statement sql(sqlite3* db, const char* query) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
    return Statement(stmt, sqlite3_finalize);
}
inline void bind(sqlite3_stmt* s, int n, const std::string& v) {
    if (sqlite3_bind_text(s, n, v.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
        throw std::runtime_error("Could not bind text");
}
inline void bind(sqlite3_stmt* s, int n, std::int64_t v) {
    if (sqlite3_bind_int64(s, n, v) != SQLITE_OK)
        throw std::runtime_error("Could not bind number");
}
inline void finish(sqlite3* db, sqlite3_stmt* s) {
    if (sqlite3_step(s) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
}
inline std::string column(sqlite3_stmt* s, int i) {
    auto p = sqlite3_column_text(s, i);
    return p ? reinterpret_cast<const char*>(p) : "";
}
inline std::int64_t number(sqlite3_stmt* s, int i) { return sqlite3_column_int64(s, i); }
inline crow::response json(crow::json::wvalue value, int status=200) {
    crow::response resp(status, value.dump());
    resp.set_header("Content-Type", "application/json; charset=utf-8");
    resp.set_header("Cache-Control", "no-store");
    resp.set_header("X-Content-Type-Options", "nosniff");
    return resp;
}
inline crow::response error(const std::string& message, int code=400) {
    crow::json::wvalue value; value["error"] = message;
     return json(std::move(value), code);
}
inline std::string value(const crow::json::rvalue& body, const char* key) {
    if (!body.has(key) || body[key].t() != crow::json::type::String) return "";
    return std::string(body[key].s());
}
inline std::int64_t integer(const crow::json::rvalue& body, const char* key) {
    if (!body.has(key) || body[key].t() != crow::json::type::Number) return 0;
    return body[key].i();
}
inline std::string clean(std::string input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = input.find_last_not_of(" \t\r\n");
    return input.substr(first,last-first+1);
}
inline std::string email(std::string s) {
    s=clean(s);
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});
    return s;
}
inline bool emailOK(const std::string& s) {
    const auto at=s.find('@'), dot=s.find('.',at==std::string::npos?0:at+1);
    return at>0 && at!=std::string::npos && dot!=std::string::npos && dot>at+1 && dot+1<s.size() && s.size()<=254;
}
inline crow::json::rvalue bodyOf(const crow::request& req) {
    if (req.body.size()>8*1024*1024) throw std::runtime_error("Request too large");
    auto parsed=crow::json::load(req.body);
    if (!parsed || parsed.t()!=crow::json::type::Object) throw std::runtime_error("Expected JSON object");
    return parsed;
}
inline bool localHost(const std::string& hostname) {
    if(hostname=="localhost" || hostname=="127.0.0.1" || hostname=="[::1]")return true;
    // Restrict HTTP access to RFC1918 LAN ranges. Public deployments require HTTPS.
    unsigned int a=0,b=0,c=0,d=0;
    char trailing=0;
    if(std::sscanf(hostname.c_str(),"%u.%u.%u.%u%c",&a,&b,&c,&d,&trailing)!=4)
        return false;
    if(a>255||b>255||c>255||d>255)return false;
    return (a==10)||(a==172&&b>=16&&b<=31)||(a==192&&b==168);
}
inline bool sameOrigin(const crow::request& req) {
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
inline std::string cookie(const crow::request& req) {
    const std::string h=req.get_header_value("Cookie");
    const std::string key="workhub_session=";
    auto start=h.find(key);
    if (start==std::string::npos || (start>0 && h[start-1]!=' ' && h[start-1]!=';')) return "";
    start+=key.size();
    auto end=h.find(';',start);
    return h.substr(start,end==std::string::npos?std::string::npos:end-start);
}
struct Actor { std::int64_t id=0; std::string email, role; };
inline Actor actor(const crow::request& req) {
    const auto token=cookie(req);
    if (token.empty()) return {};
    SessionManager sessions; UserSession s; std::string failure;
    if (!sessions.validateSession(token,s,failure)) return {};
    return {s.userId,s.email,s.role};
}
inline std::string cookieHeader(const std::string& token, int maxAge) {
    return "workhub_session="+token+"; Path=/; HttpOnly; SameSite=Strict; Max-Age="+std::to_string(maxAge);
}
inline void setup(Database& database) {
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
CREATE TABLE IF NOT EXISTS direct_call_events (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 call_id TEXT NOT NULL,
 sender_id INTEGER NOT NULL REFERENCES users(id),
 recipient_id INTEGER NOT NULL REFERENCES users(id),
 kind TEXT NOT NULL CHECK(kind IN ('hand','screen','file')),
 payload TEXT NOT NULL DEFAULT '',
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_direct_call_events_lookup
 ON direct_call_events(recipient_id,call_id,id);
CREATE TABLE IF NOT EXISTS direct_call_connections (
 call_id TEXT PRIMARY KEY,
 connected_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS company_projects (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 title TEXT NOT NULL,
 description TEXT NOT NULL DEFAULT '',
 owner_id INTEGER NOT NULL REFERENCES users(id),
 attachment_id INTEGER REFERENCES attachments(id),
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_company_projects_created ON company_projects(id DESC);
CREATE TABLE IF NOT EXISTS attachment_versions (
 id INTEGER PRIMARY KEY AUTOINCREMENT,
 attachment_id INTEGER NOT NULL REFERENCES attachments(id) ON DELETE CASCADE,
 editor_id INTEGER NOT NULL REFERENCES users(id),
 disk_path TEXT NOT NULL,
 byte_size INTEGER NOT NULL,
 created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_attachment_versions_file ON attachment_versions(attachment_id,id DESC);

)SQL";
    char* e=nullptr;int result=sqlite3_exec(db.get(),statements,nullptr,nullptr,&e);
    if(result!=SQLITE_OK) {std::string msg=e?e:"schema error";sqlite3_free(e);throw std::runtime_error(msg);}
}
inline bool userExists(sqlite3* db, std::int64_t id) {
    auto st=sql(db,"SELECT 1 FROM users WHERE id=?1 AND status='active'");
     bind(st.get(),1,id);return sqlite3_step(st.get())==SQLITE_ROW;
}
inline bool member(sqlite3* db, std::int64_t channelId, std::int64_t userId) {
    auto st=sql(db,"SELECT 1 FROM channel_members WHERE channel_id=?1 AND user_id=?2");
     bind(st.get(),1,channelId);bind(st.get(),2,userId);
    return sqlite3_step(st.get())==SQLITE_ROW;
}
inline crow::json::wvalue messageRow(sqlite3_stmt* st) {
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
inline std::vector<unsigned char> base64(const std::string& input) {
    static const std::string alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if(input.empty() || input.size()%4!=0)throw std::runtime_error("Invalid base64 length");
    std::size_t padding=0;
    if(input.back()=='=')++padding;
    if(input.size()>1 && input[input.size()-2]=='=')++padding;
    const auto contentLength=input.size()-padding;
    std::vector<unsigned char> out;
    out.reserve(contentLength*3/4);
    unsigned int buffer=0;
    int bits=0;
    for(std::size_t position=0;position<contentLength;++position) {
        const auto index=alphabet.find(input[position]);
        if(index==std::string::npos)throw std::runtime_error("Invalid base64 character or padding");
        buffer=(buffer<<6)|static_cast<unsigned int>(index);
        bits+=6;
        if(bits>=8) {
            bits-=8;
            out.push_back(static_cast<unsigned char>((buffer>>bits)&0xffu));
        }
        // Retain only the unused bits, avoiding integer overflow on long uploads.
        buffer&=(1u<<bits)-1u;
    }
    if((padding==0 && bits!=0)||(padding==1 && bits!=2)||
       (padding==2 && bits!=4)||buffer!=0)
        throw std::runtime_error("Invalid base64 padding");
    return out;
}
}

