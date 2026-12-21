#ifndef EMAIL_HPP
#define EMAIL_HPP

#include <string>

namespace EmailService {

    bool sendTemporaryPasswordEmail(
        const std::string& recipientEmail,
        const std::string& employeeName,
        const std::string& temporaryPassword,
        std::string& error,
        bool testMode = false
    );

}

#endif