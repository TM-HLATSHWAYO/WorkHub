# WorkHub source code structure

This document describes the **current implemented modules**, not planned or empty placeholders.

## C++ server

| Path | Responsibility |
| --- | --- |
| `main.cpp` | Application startup, database initialization, Crow listen address and port. |
| `src/app.cpp` | HTML/JavaScript/CSS routes and health endpoint. |
| `src/collaboration.cpp` | Initialize collaboration schema and register the route modules. |
| `include/collaboration_internal.hpp` | Internal SQLite, session, response and request helpers used by collaboration modules. |
| `src/collaboration/auth.cpp` | Employee registration, login, logout and current-user endpoint. |
| `src/collaboration/messages.cpp` | People, inbox, unread/read markers, groups and direct/group messaging. |
| `src/collaboration/calls.cpp` | Direct and group call signaling, invitations, and call history. |
| `src/collaboration/files.cpp` | File uploads, permission checks, previews and downloads. |
| `src/database/database.cpp` | Embedded SQLite connection and base schema. |
| `src/models/User.cpp` | Password hashing and verification. |
| `src/services/` | Sessions, employee accounts and optional email capabilities. |

All existing API routes retain their paths. The collaboration route modules are registered from one place. Route handlers keep their current behavior; this is a source organization refactor.

## Website

| Path | Responsibility |
| --- | --- |
| `public/*.html` | HTML pages for the landing, authentication and employee workspace. |
| `public/css/style.css` | Public landing page styles. |
| `public/css/workspace.css` | Shared workspace styles. |
| `public/js/workspace.js` | Shared login/authentication, API and file-preview helpers. |
| `public/js/direct-call.js` | One-to-one WebRTC calling page. |
| `public/js/incoming.js` | Incoming call alert UI. |
| `public/js/message-notifications.js` | Incoming direct-message alerts and unread badges. |
| `public/js/script.js` | Public landing page JavaScript. |

Unused zero-byte placeholder JavaScript, CSS, HTML and C++ files were removed. They were not compiled, loaded or routed and did not implement features. Future functionality should be added as real modules with tests, not empty files.

## Data, dependencies and tests

- `data/workhub.db`: SQLite database created locally (not committed).
- `data/uploads/`: Local uploaded files (not committed).
- `Crow/`: Crow dependency.
- `CMakeLists.txt`: Builds the C++ server and tests.
- `tests/`: Password and embedded-database checks.
- `scripts/`: Local setup helpers.
- `sql/`: Legacy SQL reference files. Runtime storage uses SQLite; these files do not initialize production data.

## Developer workflow on Windows

From the project root in PowerShell:

```powershell
# Stop an existing workhub.exe process before relinking.
git pull origin main
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build-msys2 -G Ninja
cmake --build build-msys2 --parallel 1
ctest --test-dir build-msys2 --output-on-failure
.\build-msys2\workhub.exe
```

If your existing `build-msys2` directory was configured with another generator, do not force `-G Ninja`; either reuse its generator or configure a new build directory.

Keep authentication, database access control and group membership checks when moving or modifying route handlers. Do not commit `.env`, `data/`, employee passwords, uploaded documents or private keys.

**Verification status:** Changes were applied directly to GitHub; a Windows C++ compilation and local end-to-end tests are still required.

The workspace's page-level JavaScript is split into `workspace-dashboard.js`, `workspace-messages.js`, `workspace-calls.js` and `workspace-files.js`. Shared helpers load first through `workspace.js`.
