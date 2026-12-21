
#include "database.hpp"
#include "crow.h"

#include <iostream>
#include <string>

void registerRoutes(crow::SimpleApp& app, Database& database) {

    CROW_ROUTE(app, "/")([] {
        crow::response response;

        response.code = 200;
        response.set_header("Content-Type", "text/plain");
        response.body = "Mhayise Technologies Employee System is running.";

        return response;
    });

    CROW_ROUTE(app, "/health")([&database] {
        std::string message;

        const bool connected = database.testConnection(message);

        crow::json::wvalue result;

        result["server"] = "running";
        result["database"] = connected ? "connected" : "disconnected";
        result["message"] = connected
            ? message
            : "Database connection failed. Check server configuration.";

        std::cout << message << std::endl;

        crow::response response;

        response.code = connected ? 200 : 503;
        response.set_header("Content-Type", "application/json");
        response.body = result.dump();

        return response;
    });
}
