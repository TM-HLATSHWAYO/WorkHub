
#include "auth.hpp"

#include <sodium.h>
#include <stdexcept>
#include <string>
#include <cstdint>

namespace Auth {

    namespace {

        bool initializeSodium() {
            return sodium_init() >= 0;
        }

    }

    std::string generateTemporaryPassword(std::size_t length) {

        if (!initializeSodium()) {
            throw std::runtime_error("Could not initialize password security.");
        }

        if (length < 16 || length > 128) {
            throw std::invalid_argument(
                "Temporary password length must be between 16 and 128 characters."
            );
        }

        const char alphabet[] =
            "ABCDEFGHJKLMNPQRSTUVWXYZ"
            "abcdefghijkmnopqrstuvwxyz"
            "23456789"
            "!@#$%&*+-_";

        constexpr std::size_t alphabetSize = sizeof(alphabet) - 1;

        std::string password;
        password.reserve(length);

        for (std::size_t i = 0; i < length; ++i) {
            password += alphabet[randombytes_uniform(
                static_cast<std::uint32_t>(alphabetSize)
            )];
        }

        return password;
    }

    bool hashPassword(
        const std::string& password,
        std::string& passwordHash,
        std::string& error
    ) {

        if (!initializeSodium()) {
            error = "Could not initialize password security.";
            return false;
        }

        if (password.length() < 12) {
            error = "Password must contain at least 12 characters.";
            return false;
        }

        char hash[crypto_pwhash_STRBYTES] = {};

        if (crypto_pwhash_str(
            hash,
            password.c_str(),
            static_cast<unsigned long long>(password.length()),
            crypto_pwhash_OPSLIMIT_INTERACTIVE,
            crypto_pwhash_MEMLIMIT_INTERACTIVE
        ) != 0) {
            error = "Password hashing failed.";
            sodium_memzero(hash, sizeof(hash));
            return false;
        }

        passwordHash = hash;

        sodium_memzero(hash, sizeof(hash));
        error.clear();

        return true;
    }

    bool verifyPassword(
        const std::string& password,
        const std::string& passwordHash
    ) {

        if (!initializeSodium() || passwordHash.empty()) {
            return false;
        }

        return crypto_pwhash_str_verify(
            passwordHash.c_str(),
            password.c_str(),
            static_cast<unsigned long long>(password.length())
        ) == 0;
    }

}
