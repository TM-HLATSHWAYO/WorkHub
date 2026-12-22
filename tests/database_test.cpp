#include "database.hpp"
#include <sqlite3.h>
#include <filesystem>
#include <iostream>
#include <string>

int main() {
    try {
        Database database;
        std::string message;
        if (!database.testConnection(message)) {
            std::cerr << message << '\n';
            return 1;
        }
        auto connection = database.connect();
        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(connection.get(),
              "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='users';",
              -1, &statement, nullptr) != SQLITE_OK) return 1;
        const bool exists = sqlite3_step(statement) == SQLITE_ROW &&
                            sqlite3_column_int(statement, 0) == 1;
        sqlite3_finalize(statement);
        if (!exists) return 1;
        std::cout << "Embedded database and schema OK.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
