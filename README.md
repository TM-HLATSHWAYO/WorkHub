# WorkHub

WorkHub is an in-development employee and team workspace built with **C++20, Crow and PostgreSQL**. It has a responsive landing page and early backend services for employee account creation, password hashing, sessions and SMTP email.

**Development status:** The landing page and health check are available. The login, employee, manager, meetings, calendar and messaging controllers are not implemented yet. The workspace preview is illustrative and is **not** a live dashboard. Do not deploy as a production employee-management system yet.

### Fix for libpqxx C++17 compilation errors

On recent MSYS2 UCRT64 installations, libpqxx requires **C++20**. WorkHub now enables C++20 in CMake and uses the modern parameterised query API in its employee account service. If a previous compilation generated errors such as `concept does not name a type`, `std::span is not available`, `std::format is not a member of std`, or `sl has not been declared`, update to the latest commit and rebuild:

```powershell
cd "C:\Users\thula\OneDrive\Desktop\c++Wesite"
git pull origin main
Remove-Item -Recurse -Force .\build-msys2 -ErrorAction SilentlyContinue
powershell -ExecutionPolicy Bypass -File .\scripts\setup-msys2.ps1
```

The errors shown in the previous log were caused by compiling C++20 library headers in C++17 mode. If a **new** error occurs after this fix, capture the first compiler error and its context. These changes have not been tested on your machine.

## Alternative: MSYS2 UCRT64 (g++ and Ninja)

If `g++ --version`, `cmake --version` and `ninja --version` already work with `C:\msys64\ucrt64\bin`, you can use the MSYS2 build instead of Visual Studio. **Do not mix MSYS2 libraries with the Visual Studio/vcpkg build directory.**

Open the **MSYS2 UCRT64** terminal, install the following packages, and allow pacman to finish:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-asio mingw-w64-ucrt-x86_64-libpqxx mingw-w64-ucrt-x86_64-libsodium mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-openssl
```

Then in **PowerShell**, run the following from your existing clone:

```powershell
cd "C:\Users\thula\OneDrive\Desktop\c++Wesite"
git pull origin main
powershell -ExecutionPolicy Bypass -File .\scripts\setup-msys2.ps1
.\build-msys2\workhub.exe
```

The second script uses `C:\msys64\ucrt64` and a separate `build-msys2` folder to avoid conflicting with the Visual Studio build. If your cloned project has a different directory, replace the `cd` line with its path.

The database still needs PostgreSQL and the credentials configured in `.env`. See the instructions below for creating the database. Do not use `g++ main.cpp -o website.exe`: it omits application services and libraries. The MSYS2 build has not been verified on every Windows environment.

---

## Quick Windows installation (recommended)

Use **Visual Studio 2022 Build Tools** with the **Desktop development with C++** workload. Make sure **MSVC v143 x64**, a **Windows 10/11 SDK**, and the **C++ CMake tools** are selected. The error `Unable to find a valid Visual Studio instance` means this prerequisite is incomplete; installing vcpkg packages again cannot solve it without MSVC.

Other required installations: [Git for Windows](https://git-scm.com/download/win), [CMake](https://cmake.org/download/), and [PostgreSQL for Windows](https://www.postgresql.org/download/windows/). Close and reopen PowerShell after installation.

```powershell
# Run in PowerShell once the software above is installed:
git clone https://github.com/TM-HLATSHWAYO/WorkHub.git
cd WorkHub
Copy-Item .env.example .env
notepad .env
```

Create a PostgreSQL role/database and load `sql/setup.sql` as described in the database setup section below. Then build using the included setup script:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\setup-windows.ps1
.\build\Release\workhub.exe
```

The script checks Git, CMake, and Visual Studio 2022 C++ tools; bootstraps vcpkg in `C:\vcpkg` if needed; installs all C++ dependencies from `vcpkg.json` through CMake manifest mode; builds the application; and runs the available tests. If you already have vcpkg somewhere else, set `VCPKG_ROOT` to that directory.

**Dependencies declared in `vcpkg.json`:** Asio (Crow network operations), libpqxx (PostgreSQL C++ driver), libsodium (password and session security), curl (SMTP), OpenSSL (TLS). The repository already contains Crow source code in `Crow/`. PostgreSQL Server is a separate installation; the manifest only installs client libraries. No Node.js or Python packages are needed for the current C++ application.

**Important:** Run the EXE from the WorkHub root directory so `.env` and `public/` are found. The server currently provides the public landing page and a database health check; it is not a finished employee-management app.

---

## Windows setup (PowerShell)

Install [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++** (MSVC x64, Windows SDK, CMake tools), [Git](https://git-scm.com/download/win), [PostgreSQL](https://www.postgresql.org/download/windows/) and [CMake](https://cmake.org/download/). The Visual Studio *Community* edition is also suitable.

### 1. Install vcpkg and dependencies

Open a new PowerShell window:

```powershell
if (!(Test-Path "C:\vcpkg\vcpkg.exe")) {
    if (!(Test-Path "C:\vcpkg")) { git clone https://github.com/microsoft/vcpkg.git C:\vcpkg }
    & "C:\vcpkg\bootstrap-vcpkg.bat"
}
C:\vcpkg\vcpkg.exe install libpqxx:x64-windows asio:x64-windows libsodium:x64-windows curl:x64-windows openssl:x64-windows
```

The `x64-windows` triplet requires Microsoft's **MSVC** toolchain, not MinGW. Do not run `bootstrap-vcpkg.bat` in `C:\`; it resides in `C:\vcpkg`.

### 2. Clone WorkHub

```powershell
cd $HOME
git clone https://github.com/TM-HLATSHWAYO/WorkHub.git
cd WorkHub
Copy-Item .env.example .env
notepad .env
```

Set the PostgreSQL values in `.env` for **your** local database. Never commit this file. `.env.example` contains placeholders only.

### 3. Create the database

Open SQL Shell (psql) from the Windows Start menu and connect as your PostgreSQL administrator. At the `postgres=#` prompt:

```sql
CREATE ROLE workhub_app LOGIN PASSWORD 'REPLACE_WITH_A_STRONG_LOCAL_PASSWORD';
CREATE DATABASE workhub OWNER workhub_app;
```

The PostgreSQL database name, user and password must match `.env`. Then, in PowerShell, use your installed PostgreSQL `psql.exe` (adjust version number/path if necessary):

```powershell
& "C:\Program Files\PostgreSQL\17\bin\psql.exe" -h 127.0.0.1 -U workhub_app -d workhub -f sql/setup.sql
```

Alternatively run `psql -h 127.0.0.1 -U workhub_app -d workhub -f sql/setup.sql` when psql is on PATH. The script creates a **fresh** database schema, including employee fields used by the backend. It is not a migration for existing data.

### 4. Configure, build, test and run

Run these commands from the WorkHub directory in PowerShell (with Visual Studio C++ Build Tools installed):

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\workhub.exe
```

Open:

- **Website:** http://127.0.0.1:18080/
- **Database health:** http://127.0.0.1:18080/health

The root folder must be the current working directory when starting WorkHub, because the app reads `.env` and `public/` relative to it. Stop with **Ctrl+C**.

If you already cloned the project, run `git pull origin main` from the WorkHub folder instead of cloning again.

### Troubleshooting

- **vcpkg not recognised**: use `C:\vcpkg\vcpkg.exe` directly.
- **Cannot find C++ compiler**: install Visual Studio Build Tools with *Desktop development with C++*; use MSVC for vcpkg `x64-windows`.
- **Cannot find pqxx/pqxx**: ensure libpqxx is installed for `x64-windows`, and CMake uses the toolchain file shown above.
- **Database configuration error**: save the required `DB_*` keys in your local `.env`; launch the executable from the repository root.
- **HTTP 503 on /health**: server is running, but the database connection needs attention. Check PostgreSQL service, credentials and database name.
- **CMake generator mismatch**: remove the generated `build` folder and configure again with one consistent generator.

### Code organisation

- `main.cpp` — application startup, local-only server binding.
- `src/app.cpp` — public site and database health routes.
- `public/` — HTML, CSS and JavaScript landing page.
- `src/database/` and `include/database.hpp` — PostgreSQL connectivity.
- `src/services/` — employee accounts, sessions and email.
- `sql/setup.sql` — initial schema creation for **new** databases only.
- `tests/password_test.cpp` — offline password hashing smoke test, run via CTest.

### Security

The previously committed `.env` was removed from the current branch, but **Git history can still contain it**. Rotate any real secrets that were committed. The development server now binds to `127.0.0.1` only. Before production use, implement authentication and role-based authorisation, secure cookies/CSRF defenses, input validation, user flows, monitoring and an audited schema migration plan.
