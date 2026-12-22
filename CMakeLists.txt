cmake_minimum_required(VERSION 3.20)
project(WorkHub LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(WORKHUB_BUILD_TESTS "Build password security and embedded database tests" ON)
find_package(Threads REQUIRED)
find_package(SQLite3 REQUIRED)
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
    main.cpp src/app.cpp src/collaboration.cpp
    src/collaboration/auth.cpp src/collaboration/messages.cpp
    src/collaboration/calls.cpp src/collaboration/files.cpp
    src/collaboration/projects.cpp src/collaboration/documents.cpp
    src/database/database.cpp src/models/User.cpp
    src/services/SessionService.cpp src/services/EmployeeAccountService.cpp
    src/services/EmailService.cpp)
target_include_directories(workhub PRIVATE include)
target_link_libraries(workhub PRIVATE
    Crow::Crow SQLite::SQLite3 ${WORKHUB_SODIUM_TARGET}
    CURL::libcurl OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
# Crow/Asio on Windows needs Winsock2 and the Microsoft socket extensions.
# These are Windows system libraries, not extra packages to install.
if(WIN32)
    target_link_libraries(workhub PRIVATE ws2_32 mswsock)
endif()
if(MSVC)
    target_compile_options(workhub PRIVATE /W4)
else()
    target_compile_options(workhub PRIVATE -Wall -Wextra -Wpedantic)
endif()
set_target_properties(workhub PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

if(WORKHUB_BUILD_TESTS)
    enable_testing()
    add_executable(workhub_password_test tests/password_test.cpp src/models/User.cpp)
    target_include_directories(workhub_password_test PRIVATE include)
    target_link_libraries(workhub_password_test PRIVATE ${WORKHUB_SODIUM_TARGET})
    add_test(NAME password_security COMMAND workhub_password_test)
    add_executable(workhub_database_test tests/database_test.cpp src/database/database.cpp)
    target_include_directories(workhub_database_test PRIVATE include)
    target_link_libraries(workhub_database_test PRIVATE SQLite::SQLite3)
    add_test(NAME embedded_database COMMAND workhub_database_test)
    set_tests_properties(embedded_database PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
