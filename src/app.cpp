#include "database.hpp"
#include "crow.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::string contentType(const std::string& path) {
    const auto extension = std::filesystem::path(path).extension().string();
    if (extension == ".html") return "text/html; charset=utf-8";
    if (extension == ".css") return "text/css; charset=utf-8";
    if (extension == ".js") return "text/javascript; charset=utf-8";
    if (extension == ".svg") return "image/svg+xml";
    if (extension == ".png") return "image/png";
    if (extension == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

crow::response servePublicFile(const std::string& name) {
    // Allow only explicitly mapped assets: never accept arbitrary user paths.
    const auto filePath = std::filesystem::path("public") / name;
    std::ifstream file(filePath, std::ios::binary);
    if (!file) {
        return crow::response(404, "Resource not found.");
    }
    crow::response response;
    response.code = 200;
    response.set_header("Content-Type", contentType(name));
    response.set_header("X-Content-Type-Options", "nosniff");
    response.body.assign(
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>());
    return response;
}
}

void registerCollaborationRoutes(crow::SimpleApp& app, Database& database);

void registerRoutes(crow::SimpleApp& app, Database& database) {
    registerCollaborationRoutes(app, database);
    CROW_ROUTE(app, "/")([] {
        return servePublicFile("index.html");
    });
    CROW_ROUTE(app, "/css/style.css")([] {
        return servePublicFile("css/style.css");
    });
    CROW_ROUTE(app, "/js/script.js")([] {
        return servePublicFile("js/script.js");
    });
    CROW_ROUTE(app, "/login")([] { return servePublicFile("login.html"); });
    CROW_ROUTE(app, "/register")([] { return servePublicFile("register.html"); });
    CROW_ROUTE(app, "/dashboard")([] { return servePublicFile("dashboard.html"); });
    CROW_ROUTE(app, "/messages")([] { return servePublicFile("messages.html"); });
    CROW_ROUTE(app, "/direct-call")([] { return servePublicFile("direct-call.html"); });
    CROW_ROUTE(app, "/js/message-notifications.js")([] { return servePublicFile("js/message-notifications.js"); });
    CROW_ROUTE(app, "/js/incoming.js")([] { return servePublicFile("js/incoming.js"); });
    CROW_ROUTE(app, "/js/direct-call.js")([] { return servePublicFile("js/direct-call.js"); });
    CROW_ROUTE(app, "/calls")([] { return servePublicFile("calls.html"); });
    CROW_ROUTE(app, "/projects")([] { return servePublicFile("projects.html"); });
    CROW_ROUTE(app, "/js/workspace-projects.js")([] { return servePublicFile("js/workspace-projects.js"); });
    CROW_ROUTE(app, "/files")([] { return servePublicFile("files.html"); });
    CROW_ROUTE(app, "/documents")([] { return servePublicFile("documents.html"); });
    CROW_ROUTE(app, "/js/document-editor.js")([] { return servePublicFile("js/document-editor.js"); });
    CROW_ROUTE(app, "/js/workspace-dashboard.js")([] { return servePublicFile("js/workspace-dashboard.js"); });
    CROW_ROUTE(app, "/js/workspace-messages.js")([] { return servePublicFile("js/workspace-messages.js"); });
    CROW_ROUTE(app, "/js/workspace-calls.js")([] { return servePublicFile("js/workspace-calls.js"); });
    CROW_ROUTE(app, "/js/workspace-files.js")([] { return servePublicFile("js/workspace-files.js"); });
    CROW_ROUTE(app, "/js/workspace.js")([] { return servePublicFile("js/workspace.js"); });
    CROW_ROUTE(app, "/css/workspace.css")([] { return servePublicFile("css/workspace.css"); });
    CROW_ROUTE(app, "/health")([&database] {
        std::string diagnostic;
        const bool connected = database.testConnection(diagnostic);
        crow::json::wvalue result;
        result["server"] = "running";
        result["database"] = connected ? "connected" : "disconnected";
        // Do not expose database names, users or raw exceptions via public HTTP.
        result["message"] = connected
            ? "Database connection is available."
            : "Database connection is unavailable.";
        crow::response response;
        response.code = connected ? 200 : 503;
        response.set_header("Content-Type", "application/json");
        response.set_header("Cache-Control", "no-store");
        response.set_header("X-Content-Type-Options", "nosniff");
        response.body = result.dump();
        return response;
    });
}
