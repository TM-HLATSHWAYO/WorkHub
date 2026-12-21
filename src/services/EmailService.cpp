
#include "email.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <sodium.h>
#include <stdexcept>
#include <algorithm>

namespace EmailService {

    namespace {

        struct UploadData {
            std::string content;
            std::size_t position = 0;
        };

        std::string trim(const std::string& value) {
            const std::string whitespace = " \t\r\n";
            const auto start = value.find_first_not_of(whitespace);

            if (start == std::string::npos) {
                return "";
            }

            const auto end = value.find_last_not_of(whitespace);
            return value.substr(start, end - start + 1);
        }

        std::unordered_map<std::string, std::string> readEnvFile() {
            std::unordered_map<std::string, std::string> values;
            std::ifstream file(".env");

            if (!file.is_open()) {
                return values;
            }

            std::string line;

            while (std::getline(file, line)) {
                line = trim(line);

                if (line.empty() || line[0] == '#') {
                    continue;
                }

                const auto separator = line.find('=');

                if (separator == std::string::npos) {
                    continue;
                }

                std::string key = trim(line.substr(0, separator));
                std::string value = trim(line.substr(separator + 1));

                if (value.size() >= 2) {
                    if ((value.front() == '"' && value.back() == '"') ||
                        (value.front() == '\'' && value.back() == '\'')) {
                        value = value.substr(1, value.size() - 2);
                    }
                }

                if (!key.empty()) {
                    values[key] = value;
                }
            }

            return values;
        }

        std::string getConfig(
            const std::unordered_map<std::string, std::string>& values,
            const std::string& key
        ) {
            const char* environmentValue = std::getenv(key.c_str());

            if (environmentValue != nullptr && environmentValue[0] != '\0') {
                return environmentValue;
            }

            const auto it = values.find(key);

            if (it != values.end() && !it->second.empty()) {
                return it->second;
            }

            throw std::runtime_error(
                "Missing email configuration: " + key
            );
        }

        bool validEmailAddress(const std::string& email) {
            if (email.empty() ||
                email.find('@') == std::string::npos ||
                email.find('\r') != std::string::npos ||
                email.find('\n') != std::string::npos ||
                email.find('<') != std::string::npos ||
                email.find('>') != std::string::npos) {
                return false;
            }

            return true;
        }

        std::string cleanHeaderText(std::string value) {
            value.erase(
                std::remove(value.begin(), value.end(), '\r'),
                value.end()
            );

            value.erase(
                std::remove(value.begin(), value.end(), '\n'),
                value.end()
            );

            std::string escaped;

            for (char character : value) {
                if (character == '"' || character == '\\') {
                    escaped += '\\';
                }

                escaped += character;
            }

            return escaped;
        }

        std::size_t readCallback(
            char* buffer,
            std::size_t size,
            std::size_t count,
            void* userData
        ) {
            auto* upload = static_cast<UploadData*>(userData);

            const std::size_t capacity = size * count;
            const std::size_t remaining =
                upload->content.size() - upload->position;

            const std::size_t amount =
                std::min(capacity, remaining);

            if (amount > 0) {
                std::copy_n(
                    upload->content.data() + upload->position,
                    amount,
                    buffer
                );

                upload->position += amount;
            }

            return amount;
        }

    }

    bool sendTemporaryPasswordEmail(
        const std::string& recipientEmail,
        const std::string& employeeName,
        const std::string& temporaryPassword,
        std::string& error,
        bool testMode
    ) {
        CURL* curl = nullptr;
        curl_slist* recipients = nullptr;

        try {
            if (!validEmailAddress(recipientEmail)) {
                error = "Invalid recipient email address.";
                return false;
            }

            if (temporaryPassword.empty()) {
                error = "Temporary password cannot be empty.";
                return false;
            }

            static const CURLcode initialization =
                curl_global_init(CURL_GLOBAL_DEFAULT);

            if (initialization != CURLE_OK) {
                error = "Could not initialize libcurl.";
                return false;
            }

            const auto config = readEnvFile();

            const std::string host =
                getConfig(config, "SMTP_HOST");

            const std::string port =
                getConfig(config, "SMTP_PORT");

            const std::string username =
                getConfig(config, "SMTP_USERNAME");

            std::string password =
                getConfig(config, "SMTP_PASSWORD");

            const std::string fromEmail =
                getConfig(config, "SMTP_FROM_EMAIL");

            const std::string fromName =
                getConfig(config, "SMTP_FROM_NAME");

            if (!validEmailAddress(username) ||
                !validEmailAddress(fromEmail) ||
                password.empty()) {
                error = "Invalid SMTP configuration.";
                return false;
            }

            // Google displays App Passwords in groups of four.
            // Remove spaces if they were copied into the .env file.
            password.erase(
                std::remove_if(
                    password.begin(),
                    password.end(),
                    [](unsigned char c) {
                        return std::isspace(c) != 0;
                    }
                ),
                password.end()
            );

            if (host.find_first_of("\r\n") != std::string::npos ||
                port.find_first_of("\r\n") != std::string::npos) {
                error = "Invalid SMTP server configuration.";
                return false;
            }

            const std::string smtpUrl =
                "smtp://" + host + ":" + port;

            const std::string safeName =
                cleanHeaderText(employeeName);

            const std::string safeFromName =
                cleanHeaderText(fromName);

            std::ostringstream message;

            message
                << "From: \"" << safeFromName
                << "\" <" << fromEmail << ">\r\n"
                << "To: <" << recipientEmail << ">\r\n"
                << "Subject: Your Mhayise Technologies Employee Account\r\n"
                << "MIME-Version: 1.0\r\n"
                << "Content-Type: text/plain; charset=UTF-8\r\n"
                << "Content-Transfer-Encoding: 8bit\r\n"
                << "\r\n"
                << "Hello " << safeName << ",\r\n\r\n"
                << "Your Mhayise Technologies employee account "
                << "has been created.\r\n\r\n"
                << "Your temporary login password is:\r\n\r\n"
                << temporaryPassword << "\r\n\r\n"
                << "Please log in using your registered email address "
                << "and this temporary password.\r\n\r\n"
                << "For security, you will be required to create "
                << "a new password when you first log in.\r\n\r\n"
                << "Please do not share your password with anyone.\r\n\r\n"
                << "Regards,\r\n"
                << "Mhayise Technologies\r\n";

            UploadData upload;
            upload.content = message.str();

            curl = curl_easy_init();

            if (curl == nullptr) {
                error = "Could not create the email connection.";
                sodium_memzero(password.data(), password.size());
                return false;
            }

            recipients = curl_slist_append(
                recipients,
                ("<" + recipientEmail + ">").c_str()
            );

            if (recipients == nullptr) {
                error = "Could not prepare email recipient.";
                sodium_memzero(password.data(), password.size());
                curl_easy_cleanup(curl);
                return false;
            }

            char curlError[CURL_ERROR_SIZE] = {};

            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curlError);
            curl_easy_setopt(curl, CURLOPT_URL, smtpUrl.c_str());

            curl_easy_setopt(curl, CURLOPT_USERNAME, username.c_str());
            curl_easy_setopt(curl, CURLOPT_PASSWORD, password.c_str());

            curl_easy_setopt(curl, CURLOPT_USE_SSL, CURLUSESSL_ALL);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

            curl_easy_setopt(curl, CURLOPT_MAIL_FROM,
                ("<" + fromEmail + ">").c_str());

            curl_easy_setopt(curl, CURLOPT_MAIL_RCPT, recipients);

            curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
            curl_easy_setopt(curl, CURLOPT_READFUNCTION, readCallback);
            curl_easy_setopt(curl, CURLOPT_READDATA, &upload);

            curl_easy_setopt(
                curl,
                CURLOPT_INFILESIZE_LARGE,
                static_cast<curl_off_t>(upload.content.size())
            );

            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

            const CURLcode result = curl_easy_perform(curl);

            sodium_memzero(password.data(), password.size());

            if (result != CURLE_OK) {
                error = curlError[0] != '\0'
                    ? curlError
                    : curl_easy_strerror(result);

                curl_slist_free_all(recipients);
                curl_easy_cleanup(curl);

                return false;
            }

            curl_slist_free_all(recipients);
            curl_easy_cleanup(curl);

            error.clear();
            return true;
        }
        catch (const std::exception& exception) {
            if (recipients != nullptr) {
                curl_slist_free_all(recipients);
            }

            if (curl != nullptr) {
                curl_easy_cleanup(curl);
            }

            error = exception.what();
            return false;
        }
    }

}
