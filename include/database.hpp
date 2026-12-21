
#ifndef DATABASE_HPP
#define DATABASE_HPP

#include <pqxx/pqxx>
#include <memory>
#include <string>

class Database {
private:
    std::string connectionString;

    void loadConfiguration();

public:
    Database();

    std::unique_ptr<pqxx::connection> connect();

    bool testConnection(std::string& message);
};

#endif
