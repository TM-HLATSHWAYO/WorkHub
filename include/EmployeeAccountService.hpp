
#ifndef EMPLOYEE_ACCOUNT_SERVICE_HPP
#define EMPLOYEE_ACCOUNT_SERVICE_HPP

#include <cstdint>
#include <string>

struct EmployeeAccountRequest {
    std::string firstName;
    std::string lastName;
    std::string email;
    std::string jobTitle;
    std::string phone;
    std::string role = "employee";

    std::int64_t departmentId = 0;
    std::int64_t managerId = 0;
    std::int64_t createdBy = 0;
};

struct EmployeeAccountResult {
    bool success = false;
    std::int64_t userId = 0;
    std::int64_t employeeId = 0;
    std::string message;
};

class EmployeeAccountService {
public:
    EmployeeAccountResult createAccount(
        const EmployeeAccountRequest& request
    );
};

#endif
