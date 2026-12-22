#include "EmployeeAccountService.hpp"
#include "database.hpp"
#include "auth.hpp"
#include "email.hpp"
#include <sodium.h>
#include <sqlite3.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
    return Statement(raw, sqlite3_finalize);
}
void bindText(sqlite3* db, sqlite3_stmt* stmt, int index, const std::string& value) {
    if (sqlite3_bind_text(stmt, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
}
void bindId(sqlite3* db, sqlite3_stmt* stmt, int index, std::int64_t id) {
    if (sqlite3_bind_int64(stmt, index, id) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
}
void done(sqlite3* db, sqlite3_stmt* stmt) {
    if (sqlite3_step(stmt) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
}
void execute(sqlite3* db, const char* sql) {
    char* message = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &message);
    if (rc != SQLITE_OK) {
        std::string error = message ? message : sqlite3_errmsg(db);
        sqlite3_free(message);
        throw std::runtime_error(error);
    }
}
bool exists(sqlite3* db, const char* sql, std::int64_t id) {
    auto stmt = prepare(db, sql);
    bindId(db, stmt.get(), 1, id);
    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    throw std::runtime_error(sqlite3_errmsg(db));
}
std::string trim(const std::string& v) {
    const auto start = v.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    const auto end = v.find_last_not_of(" \t\r\n");
    return v.substr(start, end - start + 1);
}
std::string normalizeEmail(std::string email) {
    email = trim(email);
    std::transform(email.begin(), email.end(), email.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return email;
}
bool validEmail(const std::string& email) {
    const auto at = email.find('@');
    if (at == std::string::npos || at == 0 || email.find('@', at + 1) != std::string::npos)
        return false;
    const auto dot = email.find('.', at + 1);
    return dot != std::string::npos && dot > at + 1 && dot < email.size() - 1;
}
}

EmployeeAccountResult EmployeeAccountService::createAccount(const EmployeeAccountRequest& request) {
    EmployeeAccountResult result;
    std::string temporaryPassword;
    auto clearPassword = [&]() {
        if (!temporaryPassword.empty()) {
            sodium_memzero(temporaryPassword.data(), temporaryPassword.size());
            temporaryPassword.clear();
        }
    };

    try {
        const auto firstName = trim(request.firstName);
        const auto lastName = trim(request.lastName);
        const auto email = normalizeEmail(request.email);
        const auto jobTitle = trim(request.jobTitle);
        const auto phone = trim(request.phone);
        const auto role = trim(request.role);
        if (firstName.empty() || lastName.empty() || firstName.size() > 100 || lastName.size() > 100)
            throw std::runtime_error("First and last names are required (maximum 100 characters each).");
        if (!validEmail(email) || email.size() > 255)
            throw std::runtime_error("Please provide a valid email address.");
        if (jobTitle.size() > 150 || phone.size() > 30)
            throw std::runtime_error("Job title or phone number exceeds allowed length.");
        if (role != "employee" && role != "manager")
            throw std::runtime_error("Only employee and manager accounts can be created here.");
        if (request.createdBy <= 0)
            throw std::runtime_error("A valid administrator ID is required.");

        Database database;
        auto db = database.connect();
        if (!exists(db.get(), "SELECT 1 FROM users WHERE id = ?1 AND role = 'admin' AND status = 'active'", request.createdBy))
            throw std::runtime_error("Only an active administrator can create employee accounts.");
        {
            auto stmt = prepare(db.get(), "SELECT 1 FROM users WHERE email = ?1 COLLATE NOCASE");
            bindText(db.get(), stmt.get(), 1, email);
            if (sqlite3_step(stmt.get()) == SQLITE_ROW)
                throw std::runtime_error("An account with this email already exists.");
        }
        if (request.departmentId > 0 &&
            !exists(db.get(), "SELECT 1 FROM departments WHERE id = ?1", request.departmentId))
            throw std::runtime_error("The selected department does not exist.");
        if (request.managerId > 0 &&
            !exists(db.get(), "SELECT 1 FROM employees e JOIN users u ON u.id = e.user_id "
                     "WHERE e.id = ?1 AND u.role = 'manager' AND u.status = 'active' "
                     "AND e.employment_status = 'active'", request.managerId))
            throw std::runtime_error("The selected manager does not exist or is inactive.");

        temporaryPassword = Auth::generateTemporaryPassword();
        std::string passwordHash, hashError;
        if (!Auth::hashPassword(temporaryPassword, passwordHash, hashError))
            throw std::runtime_error("Password hashing failed: " + hashError);

        std::int64_t userId = 0, employeeId = 0;
        execute(db.get(), "BEGIN IMMEDIATE");
        try {
            {
                auto stmt = prepare(db.get(),
                    "INSERT INTO users(email,password_hash,role,status,must_change_password,"
                    "temporary_password_expires_at,created_by) "
                    "VALUES(?1,?2,?3,'pending_email',1,datetime('now','+24 hours'),?4)");
                bindText(db.get(), stmt.get(), 1, email);
                bindText(db.get(), stmt.get(), 2, passwordHash);
                bindText(db.get(), stmt.get(), 3, role);
                bindId(db.get(), stmt.get(), 4, request.createdBy);
                done(db.get(), stmt.get());
                userId = sqlite3_last_insert_rowid(db.get());
            }
            {
                auto stmt = prepare(db.get(),
                    "INSERT INTO employees(user_id,department_id,manager_id,first_name,last_name,"
                    "job_title,phone,employment_status) VALUES(?1,?2,?3,?4,?5,?6,?7,'active')");
                bindId(db.get(), stmt.get(), 1, userId);
                if (request.departmentId > 0) bindId(db.get(), stmt.get(), 2, request.departmentId);
                if (request.managerId > 0) bindId(db.get(), stmt.get(), 3, request.managerId);
                bindText(db.get(), stmt.get(), 4, firstName);
                bindText(db.get(), stmt.get(), 5, lastName);
                bindText(db.get(), stmt.get(), 6, jobTitle);
                bindText(db.get(), stmt.get(), 7, phone);
                done(db.get(), stmt.get());
                employeeId = sqlite3_last_insert_rowid(db.get());
            }
            execute(db.get(), "COMMIT");
        } catch (...) {
            sqlite3_exec(db.get(), "ROLLBACK", nullptr, nullptr, nullptr);
            throw;
        }
        result.userId = userId;
        result.employeeId = employeeId;

        std::string emailError;
        const bool emailSent = EmailService::sendTemporaryPasswordEmail(
            email, firstName + " " + lastName, temporaryPassword, emailError, false);
        clearPassword();
        if (!emailSent) {
            result.message = "Account created but email delivery failed; account remains inactive. " + emailError;
            return result;
        }
        {
            auto stmt = prepare(db.get(),
                "UPDATE users SET status = 'active' WHERE id = ?1 AND status = 'pending_email'");
            bindId(db.get(), stmt.get(), 1, userId);
            done(db.get(), stmt.get());
            if (sqlite3_changes(db.get()) != 1)
                throw std::runtime_error("Email delivered but account activation failed.");
        }
        result.success = true;
        result.message = "Employee account created. Temporary password emailed.";
        return result;
    } catch (const std::exception& e) {
        clearPassword();
        result.success = false;
        result.message = e.what();
        return result;
    }
}
