#include "database.hpp"
#include "crow.h"

#include <exception>
#include <iostream>

void registerRoutes(crow::SimpleApp& app, Database& database);

int main() {
    try {
        Database database;
        crow::SimpleApp app;
        registerRoutes(app, database);

        std::cout << "WorkHub development server\n"
                  << "Website: http://127.0.0.1:18080/\n"
                  << "Health:  http://127.0.0.1:18080/health\n"
                  << "Press Ctrl+C to stop.\n";

        // Restrict development server to this computer.
        app.bindaddr("127.0.0.1")
           .port(18080)
           .multithreaded()
           .run();
    } catch (const std::exception& error) {
        std::cerr << "WorkHub could not start: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
