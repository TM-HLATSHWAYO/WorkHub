#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerAuthRoutes(crow::SimpleApp& app, Database& database) {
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

}
