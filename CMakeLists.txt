cmake_minimum_required(VERSION 3.16)
project(WorkHub LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBPQXX REQUIRED IMPORTED_TARGET libpqxx)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
find_package(OpenSSL REQUIRED)
find_package(CURL REQUIRED)

# Crow is vendored in this repository and requires standalone Asio.
set(CROW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CROW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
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
target_link_libraries(workhub PRIVATE Crow::Crow PkgConfig::LIBPQXX PkgConfig::SODIUM PostgreSQL::PostgreSQL OpenSSL::SSL OpenSSL::Crypto CURL::libcurl Threads::Threads)
