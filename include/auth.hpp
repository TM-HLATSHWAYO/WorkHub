
#ifndef AUTH_HPP
#define AUTH_HPP

#include <cstddef>
#include <string>

namespace Auth {

    std::string generateTemporaryPassword(std::size_t length = 24);

    bool hashPassword(
        const std::string& password,
        std::string& passwordHash,
        std::string& error
    );

    bool verifyPassword(
        const std::string& password,
        const std::string& passwordHash
    );

}

#endif
