
#ifndef SESSION_HPP
#define SESSION_HPP

#include <cstdint>
#include <string>

struct UserSession {
    std::int64_t userId = 0;
    std::string email;
    std::string role;
    std::string token;
    bool authenticated = false;
};

class SessionManager {
public:
    std::string generateToken();

    std::string hashToken(const std::string& token);

    bool createSession(
        std::int64_t userId,
        const std::string& token,
        std::string& error
    );

    bool validateSession(
        const std::string& token,
        UserSession& session,
        std::string& error
    );

    bool destroySession(
        const std::string& token,
        std::string& error
    );

    void deleteExpiredSessions();
};

#endif
