
#include "database.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <string>
#include <cctype>

namespace {

std::string trim(const std::string& value) {
    const std::string whitespace = " \t\r\n";

    const auto start = value.find_first_not_of(whitespace);

    if (start == std::string::npos) {
        return "";
    }

    const auto end = value.find_last_not_of(whitespace);

    return value.substr(start, end - start + 1);
}

std::unordered_map<std::string, std::string> readEnvFile() {
    std::unordered_map<std::string, std::string> values;

    std::ifstream file(".env");

    if (!file.is_open()) {
        return values;
    }

    std::string line;

    while (std::getline(file, line)) {
        line = trim(line);

        if (line.empty() || line[0] == '#') {
            continue;
        }

        const auto separator = line.find('=');

        if (separator == std::string::npos) {
            continue;
        }

        std::string key = trim(line.substr(0, separator));
        std::string value = trim(line.substr(separator + 1));

        if (value.size() >= 2) {
            if ((value.front() == '"' && value.back() == '"') ||
                (value.front() == '\'' && value.back() == '\'')) {
                value = value.substr(1, value.size() - 2);
            }
        }

        if (!key.empty()) {
            values[key] = value;
        }
    }

    return values;
}

std::string getConfigValue(
    const std::unordered_map<std::string, std::string>& values,
    const std::string& key
) {
    const char* environmentValue = std::getenv(key.c_str());

    if (environmentValue != nullptr && environmentValue[0] != '\0') {
        return environmentValue;
    }

    const auto it = values.find(key);

    if (it != values.end()) {
        return it->second;
    }

    throw std::runtime_error(
        "Missing database configuration: " + key
    );
}

std::string quoteConnectionValue(const std::string& value) {
    std::string escaped = "'";

    for (char character : value) {
        if (character == '\\' || character == '\'') {
            escaped += '\\';
        }

        escaped += character;
    }

    escaped += "'";

    return escaped;
}

} // namespace

Database::Database() {
    loadConfiguration();
}

void Database::loadConfiguration() {
    const auto values = readEnvFile();

    const std::string host =
        getConfigValue(values, "DB_HOST");

    const std::string port =
        getConfigValue(values, "DB_PORT");

    const std::string database =
        getConfigValue(values, "DB_NAME");

    const std::string username =
        getConfigValue(values, "DB_USER");

    const std::string password =
        getConfigValue(values, "DB_PASSWORD");

    connectionString =
        "host=" + quoteConnectionValue(host) +
        " port=" + quoteConnectionValue(port) +
        " dbname=" + quoteConnectionValue(database) +
        " user=" + quoteConnectionValue(username) +
        " password=" + quoteConnectionValue(password);
}

std::unique_ptr<pqxx::connection> Database::connect() {
    return std::make_unique<pqxx::connection>(connectionString);
}

bool Database::testConnection(std::string& message) {
    try {
        auto connection = connect();

        pqxx::read_transaction transaction(*connection);

        const auto result = transaction.exec(
            "SELECT current_database(), current_user"
        );

        message =
            "Connected to database: " +
            result[0][0].as<std::string>() +
            " as " +
            result[0][1].as<std::string>();

        return true;
    }
    catch (const std::exception& error) {
        message = error.what();
        return false;
    }
}
