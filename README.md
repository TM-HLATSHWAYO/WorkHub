# WorkHub

WorkHub is a C++/Crow and PostgreSQL employee-workspace project. It aims to combine employee accounts, team communication, meetings, calendar events and announcements.

## Current state

- A responsive public landing page is served from `/`.
- `/health` returns HTTP 200 when PostgreSQL is available, or 503 when it is not. The response does not reveal database credentials or exception text.
- Password hashing, session-management and employee-account service source code exists, but the associated browser screens and API controllers are **not wired up yet**. The landing-page workspace panel is illustrative, not an authenticated dashboard.
- This is under development and **must not be exposed to the public internet as a production HR system** until authentication, authorisation, complete API flows and deployment hardening are finished.

## Prerequisites

- A C++17-or-newer compiler (C++17 is needed for `std::filesystem`)
- CMake 3.16 or newer
- PostgreSQL and libpqxx development headers/libraries
- Crow headers (the repository contains a vendored `Crow/` tree); Crow's Asio dependency
- libsodium and an SMTP-capable environment for the existing service sources

Copy `.env.example` to `.env` and enter the connection details for your local PostgreSQL instance. Do not commit `.env`.

## Build setup

The previous root CMake file was empty. A project-level build configuration is provided now. From the repository root:

```bash
cmake -S . -B build
cmake --build build
./build/workhub
```

Run the executable **from the repository root** so it can load `.env` and the `public/` directory. Visit `http://127.0.0.1:18080/` and `http://127.0.0.1:18080/health`.

Database SQL files are in `sql/`. They are not a complete, validated migration system; check schema dependencies and add needed migrations before using the employee-account service.

## Security notes

- Keep `.env` private and rotate any credentials previously committed to Git history. A `.gitignore` file does **not** remove earlier Git history.
- The service currently binds Crow's default interface; use local development only, not an internet-facing deployment.
- Do not treat the repository's prebuilt executables as verified binaries. Rebuild from trusted source code.
- Add authentication, role checks, CSRF protection where applicable, audit logging, test coverage and secure session-cookie handling before production deployment.
