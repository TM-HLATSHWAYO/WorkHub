
#include "auth.hpp"

#include <iostream>
#include <string>

int main() {

    try {
        std::string temporaryPassword =
            Auth::generateTemporaryPassword();

        std::string passwordHash;
        std::string error;

        if (!Auth::hashPassword(
            temporaryPassword,
            passwordHash,
            error
        )) {
            std::cerr << "Hashing failed: " << error << '\n';
            return 1;
        }

        if (!Auth::verifyPassword(
            temporaryPassword,
            passwordHash
        )) {
            std::cerr << "Password verification failed.\n";
            return 1;
        }

        if (Auth::verifyPassword(
            "IncorrectPassword123!",
            passwordHash
        )) {
            std::cerr << "Incorrect password was accepted.\n";
            return 1;
        }

        std::cout << "Temporary password generation: SUCCESS\n";
        std::cout << "Argon2id password hashing: SUCCESS\n";
        std::cout << "Correct password verification: SUCCESS\n";
        std::cout << "Incorrect password rejection: SUCCESS\n";

        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
