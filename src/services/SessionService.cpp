
#include "session.hpp"
#include "database.hpp"

#include <pqxx/pqxx>
#include <sodium.h>

#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

std::string SessionManager::generateToken() {
    if (sodium_init() < 0) {
        throw std::runtime_error("Unable to initialize secure random generator.");
    }

    std::array<unsigned char, 32> randomBytes{};

    randombytes_buf(randomBytes.data(), randomBytes.size());

    std::array<char, crypto_hash_sha256_BYTES * 2 + 1> token{};

    sodium_bin2hex(
        token.data(),
        token.size(),
        randomBytes.data(),
        randomBytes.size()
    );

    return std::string(token.data());
}

std::string SessionManager::hashToken(const std::string& token) {
    if (sodium_init() < 0) {
        throw std::runtime_error("Unable to initialize libsodium.");
    }

    std::array<unsigned char, crypto_hash_sha256_BYTES> hash{};

    crypto_hash_sha256(
        hash.data(),
        reinterpret_cast<const unsigned char*>(token.data()),
        token.size()
    );

    std::array<char, crypto_hash_sha256_BYTES * 2 + 1> hashedToken{};

    sodium_bin2hex(
        hashedToken.data(),
        hashedToken.size(),
        hash.data(),
        hash.size()
    );

    return std::string(hashedToken.data());
}

bool SessionManager::createSession(
    std::int64_t userId,
    const std::string& token,
    std::string& error
) {
    try {
        if (userId <= 0 || token.empty()) {
            error = "Invalid user ID or session token.";
            return false;
        }

        Database database;
        auto connection = database.connect();

        pqxx::work transaction(*connection);

        const std::string tokenHash = hashToken(token);

        auto result = transaction.exec(
            "INSERT INTO sessions (user_id, token_hash, expires_at) "
            "SELECT id, $2, NOW() + INTERVAL '7 days' "
            "FROM users "
            "WHERE id = $1 AND status = 'active' "
            "RETURNING id",
            pqxx::params{userId, tokenHash}
        );

        if (result.empty()) {
            error = "User does not exist or is not active.";
            return false;
        }

        transaction.commit();

        error.clear();
        return true;
    }
    catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

bool SessionManager::validateSession(
    const std::string& token,
    UserSession& session,
    std::string& error
) {
    try {
        if (token.empty()) {
            error = "Session token is missing.";
            return false;
        }

        Database database;
        auto connection = database.connect();

        pqxx::work transaction(*connection);

        const std::string tokenHash = hashToken(token);

        auto result = transaction.exec(
            "SELECT u.id, u.email, u.role "
            "FROM sessions s "
            "JOIN users u ON u.id = s.user_id "
            "WHERE s.token_hash = $1 "
            "AND s.expires_at > NOW() "
            "AND u.status = 'active' "
            "LIMIT 1",
            pqxx::params{tokenHash}
        );

        if (result.empty()) {
            transaction.commit();

            session = UserSession{};
            error = "Session is invalid or has expired.";
            return false;
        }

        const auto row = result[0];

        session.userId = row["id"].as<std::int64_t>();
        session.email = row["email"].as<std::string>();
        session.role = row["role"].as<std::string>();
        session.token = token;
        session.authenticated = true;

        transaction.exec(
            "UPDATE sessions "
            "SET last_activity_at = NOW() "
            "WHERE token_hash = $1",
            pqxx::params{tokenHash}
        );

        transaction.commit();

        error.clear();
        return true;
    }
    catch (const std::exception& exception) {
        session = UserSession{};
        error = exception.what();
        return false;
    }
}

bool SessionManager::destroySession(
    const std::string& token,
    std::string& error
) {
    try {
        if (token.empty()) {
            error = "Session token is missing.";
            return false;
        }

        Database database;
        auto connection = database.connect();

        pqxx::work transaction(*connection);

        const std::string tokenHash = hashToken(token);

        transaction.exec(
            "DELETE FROM sessions WHERE token_hash = $1",
            pqxx::params{tokenHash}
        );

        transaction.commit();

        error.clear();
        return true;
    }
    catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

void SessionManager::deleteExpiredSessions() {
    try {
        Database database;
        auto connection = database.connect();

        pqxx::work transaction(*connection);

        transaction.exec(
            "DELETE FROM sessions WHERE expires_at <= NOW()"
        );

        transaction.commit();
    }
    catch (const std::exception&) {
        // Expired-session cleanup can be retried later.
    }
}
