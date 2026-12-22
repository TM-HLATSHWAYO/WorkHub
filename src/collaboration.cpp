#include "collaboration_internal.hpp"

using namespace workhub::collaboration;

void registerAuthRoutes(crow::SimpleApp& app, Database& database);
void registerMessagingRoutes(crow::SimpleApp& app, Database& database);
void registerCallRoutes(crow::SimpleApp& app, Database& database);
void registerFileRoutes(crow::SimpleApp& app, Database& database);
void registerProjectRoutes(crow::SimpleApp& app, Database& database);
void registerDocumentRoutes(crow::SimpleApp& app, Database& database);

void registerCollaborationRoutes(crow::SimpleApp& app, Database& database) {
    setup(database);
    registerAuthRoutes(app,database);
    registerMessagingRoutes(app,database);
    registerCallRoutes(app,database);
    registerFileRoutes(app,database);
    registerProjectRoutes(app,database);
    registerDocumentRoutes(app,database);
}
