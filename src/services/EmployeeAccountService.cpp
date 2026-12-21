
#include "EmployeeAccountService.hpp"

#include "database.hpp"
#include "auth.hpp"
#include "email.hpp"

#include <pqxx/pqxx>
#include <sodium.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>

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

std::string normalizeEmail(std::string email) {
    email = trim(email);

    std::transform(
        email.begin(),
        email.end(),
        email.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
        }
    );

    return email;
}

bool isValidEmail(const std::string& email) {
    const auto at = email.find('@');

    if (at == std::string::npos || at == 0) {
        return false;
    }

    if (email.find('@', at + 1) != std::string::npos) {
        return false;
    }

    const auto dot = email.find('.', at + 1);

    return dot != std::string::npos &&
           dot > at + 1 &&
           dot < email.size() - 1;
}

} // namespace

EmployeeAccountResult EmployeeAccountService::createAccount(
    const EmployeeAccountRequest& request
) {
    EmployeeAccountResult result;

    std::string temporaryPassword;

    auto clearTemporaryPassword = [&temporaryPassword]() {
        if (!temporaryPassword.empty()) {
            sodium_memzero(
                temporaryPassword.data(),
                temporaryPassword.size()
            );

            temporaryPassword.clear();
        }
    };

    try {
        const std::string firstName = trim(request.firstName);
        const std::string lastName = trim(request.lastName);
        const std::string email = normalizeEmail(request.email);
        const std::string jobTitle = trim(request.jobTitle);
        const std::string phone = trim(request.phone);
        const std::string role = trim(request.role);

        if (firstName.empty() || lastName.empty()) {
            throw std::runtime_error(
                "First name and last name are required."
            );
        }

        if (firstName.size() > 100 || lastName.size() > 100) {
            throw std::runtime_error(
                "Employee names cannot exceed 100 characters."
            );
        }

        if (!isValidEmail(email) || email.size() > 255) {
            throw std::runtime_error(
                "Please provide a valid email address."
            );
        }

        if (jobTitle.size() > 150 || phone.size() > 30) {
            throw std::runtime_error(
                "Job title or phone number exceeds the allowed length."
            );
        }

        if (role != "employee" && role != "manager") {
            throw std::runtime_error(
                "Only employee and manager accounts can be created here."
            );
        }

        if (request.createdBy <= 0) {
            throw std::runtime_error(
                "A valid administrator ID is required."
            );
        }

        Database database;
        auto connection = database.connect();

        if (!connection || !connection->is_open()) {
            throw std::runtime_error(
                "Could not connect to the database."
            );
        }

        std::int64_t userId = 0;
        std::int64_t employeeId = 0;

        // Verify that the account creator is an active administrator.
        {
            pqxx::read_transaction transaction(*connection);

            const auto administrator = transaction.exec_params(
                "SELECT id FROM public.users "
                "WHERE id = $1 "
                "AND role = 'admin' "
                "AND status = 'active'",
                request.createdBy
            );

            if (administrator.empty()) {
                throw std::runtime_error(
                    "Only an active administrator can create employee accounts."
                );
            }

            const auto existingUser = transaction.exec_params(
                "SELECT id FROM public.users WHERE email = $1",
                email
            );

            if (!existingUser.empty()) {
                throw std::runtime_error(
                    "An account with this email address already exists."
                );
            }

            if (request.departmentId > 0) {
                const auto department = transaction.exec_params(
                    "SELECT id FROM public.departments WHERE id = $1",
                    request.departmentId
                );

                if (department.empty()) {
                    throw std::runtime_error(
                        "The selected department does not exist."
                    );
                }
            }

            if (request.managerId > 0) {
                const auto manager = transaction.exec_params(
                    "SELECT e.id "
                    "FROM public.employees e "
                    "JOIN public.users u ON u.id = e.user_id "
                    "WHERE e.id = $1 "
                    "AND u.role = 'manager' "
                    "AND u.status = 'active' "
                    "AND e.employment_status = 'active'",
                    request.managerId
                );

                if (manager.empty()) {
                    throw std::runtime_error(
                        "The selected manager does not exist or is inactive."
                    );
                }
            }
        }

        // Generate and securely hash the temporary password.
        temporaryPassword = Auth::generateTemporaryPassword();

        std::string passwordHash;
        std::string hashError;

        if (!Auth::hashPassword(
                temporaryPassword,
                passwordHash,
                hashError
            )) {
            throw std::runtime_error(
                "Password hashing failed: " + hashError
            );
        }

        // Create the login account and employee profile atomically.
        {
            pqxx::work transaction(*connection);

            const auto user = transaction.exec_params(
                "INSERT INTO public.users "
                "(email, password_hash, role, status, "
                "must_change_password, temporary_password_expires_at, "
                "created_by) "
                "VALUES ($1, $2, $3, 'pending_email', TRUE, "
                "NOW() + INTERVAL '24 hours', $4) "
                "RETURNING id",
                email,
                passwordHash,
                role,
                request.createdBy
            );

            userId = user[0][0].as<std::int64_t>();

            const auto employee = transaction.exec_params(
                "INSERT INTO public.employees "
                "(user_id, department_id, manager_id, "
                "first_name, last_name, job_title, phone, employment_status) "
                "VALUES ($1, NULLIF($2, 0), NULLIF($3, 0), "
                "$4, $5, NULLIF($6, ''), NULLIF($7, ''), 'active') "
                "RETURNING id",
                userId,
                request.departmentId,
                request.managerId,
                firstName,
                lastName,
                jobTitle,
                phone
            );

            employeeId = employee[0][0].as<std::int64_t>();

            transaction.commit();
        }

        // Do not hold a database transaction open during SMTP delivery.
        std::string emailError;

        const bool emailSent =
            EmailService::sendTemporaryPasswordEmail(
                email,
                firstName + " " + lastName,
                temporaryPassword,
                emailError,
                false
            );

        clearTemporaryPassword();

        if (!emailSent) {
            result.userId = userId;
            result.employeeId = employeeId;
            result.message =
                "The account was created but the temporary-password email "
                "could not be delivered. The account remains inactive. "
                "Email error: " + emailError;

            return result;
        }

        // Activate the account only after successful email delivery.
        {
            pqxx::work transaction(*connection);

            const auto activation = transaction.exec_params(
                "UPDATE public.users "
                "SET status = 'active' "
                "WHERE id = $1 "
                "AND status = 'pending_email'",
                userId
            );

            if (activation.affected_rows() != 1) {
                throw std::runtime_error(
                    "The email was sent, but the account could not be "
                    "activated. The account remains pending_email."
                );
            }

            transaction.commit();
        }

        result.success = true;
        result.userId = userId;
        result.employeeId = employeeId;
        result.message =
            "Employee account created successfully. "
            "The temporary password has been emailed to the employee.";

        return result;
    }
    catch (const std::exception& error) {
        clearTemporaryPassword();
        result.success = false;
        result.message = error.what();
        return result;
    }
}
