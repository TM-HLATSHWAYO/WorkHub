# WorkHub

WorkHub is an in-development employee and team workspace built with **C++20, Crow, and embedded SQLite**.

## Local database — no PostgreSQL server needed

WorkHub now creates and opens **`data/workhub.db`** automatically when the server starts. The C++ code uses SQLite to create tables for users, employees, departments, sessions, messages, meetings, calendar events, announcements, and audit logs. SQLite is an embedded database, so there is **no database server, port, database username, password, or separate schema installation**. The `data/` directory is excluded from Git to protect local records. Set `WORKHUB_DB_PATH` as a process environment variable to change its location.

The old PostgreSQL `sql/*.sql` files are retained only for legacy reference. **Do not run `sql/setup.sql` for the SQLite version.** Existing PostgreSQL records are **not automatically migrated**. Back up and export any records before retiring PostgreSQL. Back up the database using SQLite's backup API or `VACUUM INTO` rather than copying the file during active writes.

**Project status:** The landing page and `/health` route work in source, and the database and internal employee/session services now use SQLite. Sign-in, employee management, dashboard, messaging, meetings and calendar HTTP controllers are still placeholders. This is not a production-ready employee-management system.

## Install and run with MSYS2 UCRT64 (recommended for your g++ setup)

Install [MSYS2](https://www.msys2.org/) if missing, then open the **MSYS2 UCRT64 terminal**, not ordinary PowerShell, and install the development packages:

```bash
pacman -Syu
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-asio mingw-w64-ucrt-x86_64-sqlite3 mingw-w64-ucrt-x86_64-libsodium mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-openssl
```

If pacman requests a terminal restart during `-Syu`, reopen MSYS2 UCRT64 and complete the update before proceeding.

In **PowerShell**, from your existing repository:

```powershell
cd "C:\Users\thula\OneDrive\Desktop\c++Wesite"
git pull origin main
Remove-Item -Recurse -Force .\build-msys2 -ErrorAction SilentlyContinue
powershell -ExecutionPolicy Bypass -File .\scripts\setup-msys2.ps1
.\build-msys2\workhub.exe
```

Keep the repository root as your working directory so `public/` and `data/` resolve correctly. Visit http://127.0.0.1:18080/ for the landing page or http://127.0.0.1:18080/health for the SQLite health check. Stop with Ctrl+C. The database is created on first start; no `.env` file is necessary for the database.

## Alternative: Visual Studio 2022 and vcpkg

Install [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++**, [Git](https://git-scm.com/download/win), and [CMake](https://cmake.org/download/). The PowerShell script sets up vcpkg and installs Asio, SQLite3, libsodium, curl, and OpenSSL using `vcpkg.json`.

```powershell
cd "C:\Users\thula\OneDrive\Desktop\c++Wesite"
git pull origin main
Remove-Item -Recurse -Force .\build -ErrorAction SilentlyContinue
powershell -ExecutionPolicy Bypass -File .\scripts\setup-windows.ps1
.\build\Release\workhub.exe
```

Use one compiler toolchain consistently. `build/` is for Visual Studio; `build-msys2/` is for MSYS2.

## Local database configuration

Default: `data/workhub.db`. For a different local database file, set `$env:WORKHUB_DB_PATH = "C:\workhub-data\workhub.db"` before launching from PowerShell. Parent directories are created automatically. The email service still uses SMTP settings from environment variables or an optional local `.env` file when employee onboarding is integrated into HTTP routes. Do not commit real credentials.

## Security and next development steps

The HTTP server binds to localhost. Add complete authentication routes, authorization checks, CSRF protections, secure session cookies, error handling, database migrations and integration tests before using WorkHub with real employee records. A local SQLite database is convenient for a single-user or local development setup, not a drop-in replacement for a centralized multi-user server.

**Note:** Source changes have been pushed, but the new MSYS2 and Windows builds have not yet been executed on your computer. If a build fails, provide the first error from the fresh build output.
