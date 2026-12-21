
#include "database.hpp"
#include "crow.h"

#include <iostream>
#include <exception>

void registerRoutes(crow::SimpleApp& app, Database& database);

int main() {
    try {
        Database database;

        crow::SimpleApp app;

        registerRoutes(app, database);

        std::cout << "Mhayise Employee System starting..." << std::endl;
        std::cout << "Website: http://127.0.0.1:18080" << std::endl;
        std::cout << "Database test: http://127.0.0.1:18080/health" << std::endl;

        app.port(18080)
           .multithreaded()
           .run();
    }
    catch (const std::exception& error) {
        std::cerr << "Application startup failed: "
                  << error.what() << std::endl;

        return 1;
    }

    return 0;
}
