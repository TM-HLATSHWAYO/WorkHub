
#include "auth.hpp"
#include "email.hpp"

#include <iostream>
#include <string>

int main() {
    try {
        const std::string recipient =
            "YOUR_GMAIL_ADDRESS@gmail.com";

        const std::string temporaryPassword =
            Auth::generateTemporaryPassword();

        std::string error;

        std::cout << "Starting Gmail delivery test...\n";
        std::cout << "Generating test password...\n";

        const bool sent =
            EmailService::sendTemporaryPasswordEmail(
                recipient,
                "Gmail Delivery Test",
                temporaryPassword,
                error,
                true
            );

        if (!sent) {
            std::cerr << "Email delivery failed: "
                      << error << '\n';
            return 1;
        }

        std::cout << "Gmail accepted the test email.\n";
        std::cout << "Check your inbox and spam folder.\n";

        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "Test failed: "
                  << error.what() << '\n';
        return 1;
    }
}
