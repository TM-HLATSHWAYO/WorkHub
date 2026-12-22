#include "session.hpp"
#include "database.hpp"
#include <sodium.h>
#include <sqlite3.h>
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    return Statement(raw, sqlite3_finalize);
}

void bindText(sqlite3* db, sqlite3_stmt* statement, int index, const std::string& value) {
    if (sqlite3_bind_text(statement, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

void bindId(sqlite3* db, sqlite3_stmt* statement, int index, std::int64_t id) {
    if (sqlite3_bind_int64(statement, index, id) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

void done(sqlite3* db, sqlite3_stmt* statement) {
    if (sqlite3_step(statement) != SQLITE_DONE) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}
}

std::string SessionManager::generateToken() {
    if (sodium_init() < 0) throw std::runtime_error("Unable to initialize secure random generator.");
    std::array<unsigned char, 32> randomBytes{};
    randombytes_buf(randomBytes.data(), randomBytes.size());
    std::array<char, crypto_hash_sha256_BYTES * 2 + 1> token{};
    sodium_bin2hex(token.data(), token.size(), randomBytes.data(), randomBytes.size());
    return std::string(token.data());
}

std::string SessionManager::hashToken(const std::string& token) {
    if (sodium_init() < 0) throw std::runtime_error("Unable to initialize libsodium.");
    std::array<unsigned char, crypto_hash_sha256_BYTES> hash{};
    crypto_hash_sha256(hash.data(), reinterpret_cast<const unsigned char*>(token.data()), token.size());
    std::array<char, crypto_hash_sha256_BYTES * 2 + 1> output{};
    sodium_bin2hex(output.data(), output.size(), hash.data(), hash.size());
    return std::string(output.data());
}

bool SessionManager::createSession(std::int64_t userId, const std::string& token, std::string& error) {
    try {
        if (userId <= 0 || token.empty()) { error = "Invalid user ID or session token."; return false; }
        Database database;
        auto db = database.connect();
        auto statement = prepare(db.get(),
            "INSERT INTO sessions(user_id, token_hash, expires_at) "
            "SELECT id, ?2, datetime('now', '+7 days') FROM users "
            "WHERE id = ?1 AND status = 'active'");
        bindId(db.get(), statement.get(), 1, userId);
        bindText(db.get(), statement.get(), 2, hashToken(token));
        done(db.get(), statement.get());
        if (sqlite3_changes(db.get()) != 1) { error = "User does not exist or is not active."; return false; }
        error.clear(); return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

bool SessionManager::validateSession(const std::string& token, UserSession& session, std::string& error) {
    session = UserSession{};
    try {
        if (token.empty()) { error = "Session token is missing."; return false; }
        Database database;
        auto db = database.connect();
        const auto tokenHash = hashToken(token);
        {
            auto statement = prepare(db.get(),
                "SELECT u.id, u.email, u.role FROM sessions s "
                "JOIN users u ON u.id = s.user_id "
                "WHERE s.token_hash = ?1 AND s.expires_at > datetime('now') "
                "AND u.status = 'active' LIMIT 1");
            bindText(db.get(), statement.get(), 1, tokenHash);
            const int rc = sqlite3_step(statement.get());
            if (rc == SQLITE_DONE) { error = "Session is invalid or has expired."; return false; }
            if (rc != SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db.get()));
            session.userId = sqlite3_column_int64(statement.get(), 0);
            session.email = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 1));
            session.role = reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 2));
        }
        {
            auto statement = prepare(db.get(),
                "UPDATE sessions SET last_activity_at = CURRENT_TIMESTAMP WHERE token_hash = ?1");
            bindText(db.get(), statement.get(), 1, tokenHash);
            done(db.get(), statement.get());
        }
        session.token = token;
        session.authenticated = true;
        error.clear(); return true;
    } catch (const std::exception& e) { session = UserSession{}; error = e.what(); return false; }
}

bool SessionManager::destroySession(const std::string& token, std::string& error) {
    try {
        if (token.empty()) { error = "Session token is missing."; return false; }
        Database database;
        auto db = database.connect();
        auto statement = prepare(db.get(), "DELETE FROM sessions WHERE token_hash = ?1");
        bindText(db.get(), statement.get(), 1, hashToken(token));
        done(db.get(), statement.get());
        error.clear(); return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

void SessionManager::deleteExpiredSessions() {
    try {
        Database database;
        auto db = database.connect();
        auto statement = prepare(db.get(), "DELETE FROM sessions WHERE expires_at <= datetime('now')");
        done(db.get(), statement.get());
    } catch (const std::exception&) { /* Cleanup is best effort. */ }
}
