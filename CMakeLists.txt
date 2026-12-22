cmake_minimum_required(VERSION 3.20)
project(WorkHub LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(WORKHUB_BUILD_TESTS "Build offline password-security tests" ON)

find_package(Threads REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(libpqxx CONFIG REQUIRED)
if(MINGW)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
    set(WORKHUB_SODIUM_TARGET PkgConfig::SODIUM)
else()
    find_package(unofficial-sodium CONFIG REQUIRED)
    set(WORKHUB_SODIUM_TARGET unofficial-sodium::sodium)
endif()
find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)

set(CROW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CROW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CROW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(Crow)

add_executable(workhub
    main.cpp
    src/app.cpp
    src/database/database.cpp
    src/models/User.cpp
    src/services/SessionService.cpp
    src/services/EmployeeAccountService.cpp
    src/services/EmailService.cpp
)
target_include_directories(workhub PRIVATE include)
target_link_libraries(workhub PRIVATE
    Crow::Crow
    libpqxx::pqxx
    ${WORKHUB_SODIUM_TARGET}
    PostgreSQL::PostgreSQL
    CURL::libcurl
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
)
if(MSVC)
    target_compile_options(workhub PRIVATE /W4)
else()
    target_compile_options(workhub PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Always run from the project root so that public/ and .env are accessible.
set_target_properties(workhub PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

if(WORKHUB_BUILD_TESTS)
    enable_testing()
    add_executable(workhub_password_test tests/password_test.cpp src/models/User.cpp)
    target_include_directories(workhub_password_test PRIVATE include)
    target_link_libraries(workhub_password_test PRIVATE ${WORKHUB_SODIUM_TARGET})
    add_test(NAME password_security COMMAND workhub_password_test)
endif()
