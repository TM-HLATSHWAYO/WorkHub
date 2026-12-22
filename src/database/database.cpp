#include "database.hpp"
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
void check(int code, sqlite3* db, const char* action) {
    if (code != SQLITE_OK) {
        throw std::runtime_error(std::string(action) + ": " + sqlite3_errmsg(db));
    }
}

constexpr const char* schema = R"SQL(
CREATE TABLE IF NOT EXISTS users (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  email TEXT NOT NULL UNIQUE COLLATE NOCASE,
  password_hash TEXT NOT NULL,
  role TEXT NOT NULL DEFAULT 'employee' CHECK(role IN ('admin','manager','employee')),
  status TEXT NOT NULL DEFAULT 'active' CHECK(status IN ('active','pending_email','disabled')),
  must_change_password INTEGER NOT NULL DEFAULT 0,
  temporary_password_expires_at TEXT,
  created_by INTEGER REFERENCES users(id) ON DELETE SET NULL,
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS departments (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  department_name TEXT NOT NULL UNIQUE
);
CREATE TABLE IF NOT EXISTS employees (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER UNIQUE REFERENCES users(id) ON DELETE SET NULL,
  department_id INTEGER REFERENCES departments(id),
  manager_id INTEGER REFERENCES employees(id),
  first_name TEXT NOT NULL, last_name TEXT NOT NULL,
  job_title TEXT, phone TEXT,
  employment_status TEXT NOT NULL DEFAULT 'active',
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS sessions (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  token_hash TEXT NOT NULL UNIQUE,
  expires_at TEXT NOT NULL,
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
  last_activity_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS messages (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  sender_id INTEGER NOT NULL REFERENCES users(id),
  subject TEXT NOT NULL, body TEXT NOT NULL,
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS message_recipients (
  message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,
  recipient_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  is_read INTEGER NOT NULL DEFAULT 0, read_at TEXT,
  PRIMARY KEY(message_id,recipient_id)
);
CREATE TABLE IF NOT EXISTS meetings (
  id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL,
  description TEXT, host_id INTEGER REFERENCES users(id) ON DELETE SET NULL,
  meeting_date TEXT NOT NULL,
  meeting_status TEXT NOT NULL DEFAULT 'scheduled'
    CHECK(meeting_status IN ('scheduled','live','completed','cancelled')),
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS meeting_participants (
  meeting_id INTEGER NOT NULL REFERENCES meetings(id) ON DELETE CASCADE,
  user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  attendance_status TEXT NOT NULL DEFAULT 'invited'
    CHECK(attendance_status IN ('invited','accepted','declined','attended','absent')),
  PRIMARY KEY(meeting_id,user_id)
);
CREATE TABLE IF NOT EXISTS events (
  id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL,
  description TEXT, event_date TEXT NOT NULL, end_date TEXT,
  created_by INTEGER REFERENCES users(id) ON DELETE SET NULL,
  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
  CHECK(end_date IS NULL OR end_date >= event_date)
);
CREATE TABLE IF NOT EXISTS announcements (
  id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, body TEXT NOT NULL,
  published_by INTEGER REFERENCES users(id) ON DELETE SET NULL,
  published_at TEXT, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS audit_logs (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id INTEGER REFERENCES users(id) ON DELETE SET NULL,
  action TEXT NOT NULL, entity_type TEXT, entity_id INTEGER,
  details TEXT, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);
CREATE INDEX IF NOT EXISTS idx_sessions_expiry ON sessions(expires_at);
CREATE INDEX IF NOT EXISTS idx_employees_department ON employees(department_id);
CREATE INDEX IF NOT EXISTS idx_employees_manager ON employees(manager_id);
CREATE INDEX IF NOT EXISTS idx_messages_sender ON messages(sender_id);
CREATE INDEX IF NOT EXISTS idx_meetings_date ON meetings(meeting_date);
CREATE INDEX IF NOT EXISTS idx_events_date ON events(event_date);
CREATE INDEX IF NOT EXISTS idx_audit_created ON audit_logs(created_at);
)SQL";
}

Database::Database() {
    const char* configured = std::getenv("WORKHUB_DB_PATH");
    path_ = (configured && *configured) ? configured : "data/workhub.db";
    initialize();
}

Database::Connection Database::connect() const {
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(
        path_.c_str(), &raw,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
    Connection db(raw);
    if (rc != SQLITE_OK) {
        throw std::runtime_error(std::string("Could not open local database: ") +
                                 (raw ? sqlite3_errmsg(raw) : "out of memory"));
    }
    check(sqlite3_busy_timeout(db.get(), 5000), db.get(), "busy timeout");
    execute(db.get(), "PRAGMA foreign_keys = ON;");
    return db;
}

void Database::execute(sqlite3* db, const char* sql) {
    char* error = nullptr;
    const int result = sqlite3_exec(db, sql, nullptr, nullptr, &error);
    if (result != SQLITE_OK) {
        const std::string message = error ? error : sqlite3_errmsg(db);
        sqlite3_free(error);
        throw std::runtime_error("SQLite: " + message);
    }
}

void Database::initialize() {
    const auto parent = std::filesystem::path(path_).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    auto db = connect();
    execute(db.get(), "PRAGMA journal_mode = WAL;");
    execute(db.get(), schema);
}

bool Database::testConnection(std::string& message) const {
    try {
        auto db = connect();
        sqlite3_stmt* raw = nullptr;
        check(sqlite3_prepare_v2(db.get(), "PRAGMA quick_check;", -1, &raw, nullptr),
              db.get(), "database health check");
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
        if (sqlite3_step(statement.get()) == SQLITE_ROW &&
            std::string(reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0))) == "ok") {
            message = "Local SQLite database is available.";
            return true;
        }
        message = "Database integrity check failed.";
    } catch (const std::exception& error) {
        message = error.what();
    }
    return false;
}
