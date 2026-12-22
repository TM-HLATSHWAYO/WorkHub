#pragma once
#include <sqlite3.h>
#include <memory>
#include <string>

class Database {
public:
    struct ConnectionDeleter {
        void operator()(sqlite3* connection) const noexcept {
            if (connection) sqlite3_close(connection);
        }
    };
    using Connection = std::unique_ptr<sqlite3, ConnectionDeleter>;

    Database();
    Connection connect() const;
    bool testConnection(std::string& message) const;
    const std::string& path() const noexcept { return path_; }
private:
    std::string path_;
    static void execute(sqlite3* db, const char* sql);
    void initialize();
};
