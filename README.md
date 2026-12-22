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

## Collaboration features (first development iteration)

Separate routes: `/register`, `/login`, `/dashboard`, `/messages`, `/calls`, `/files`. The application uses local SQLite for account records, sessions, direct messages, groups, uploads, and WebRTC call signaling. Registration creates an employee account, sign-in establishes an HttpOnly same-site session cookie, and employee messages are read and written through authenticated endpoints. Files/voice notes (5 MB each) can be sent through messages. Group owners can add registered employees by selecting a group after creating it.

**Calling limitations:** WebRTC peer connections use the public Google STUN service and SQLite-backed signaling polled in the browser. Video/audio calling is experimental and may only connect on compatible local/open networks. It does **not** include a TURN relay, production-scale conferencing SFU, guaranteed group-call reliability, persistent call rooms, call invitations/notifications, screen sharing, or background signaling. Browsers require microphone/camera permission and a secure context (localhost is permitted). Do not expose this dev server to the public Internet.

**Security limitations:** The user interface is an initial integrated feature set rather than production-ready software. Additional work is needed on registration controls, account verification, upload scanning, request-rate limiting, session lifecycle, group management, auditing, stronger CSRF defenses, reliable real-time messaging and deployment.

To update and compile after pulling:

```powershell
cd "C:\Users\thula\OneDrive\Desktop\c++Wesite"
git pull origin main
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake --build build-msys2 --parallel 1
ctest --test-dir build-msys2 --output-on-failure
.\build-msys2\workhub.exe
```

Open `http://127.0.0.1:18080/register` and create two test users in different browser profiles to exercise messaging. This repository build has not been run on your Windows machine by ChatGPT.


## Employee messaging and individual video calls

The authenticated workspace now includes:

- **Dashboard inbox**: last direct message from each colleague and unread counts.
- **Messages** (`/messages`): click a colleague to see the conversation history, open attached files, type and send a reply, or click **Reply** beneath an incoming message. New direct messages are polled while the page is open. Reading a direct conversation updates its unread marker.
- **One-to-one calls** (`/direct-call`): select a colleague and start a video or voice call. The colleague sees an incoming invitation on the dashboard, messages, or calls page, and may answer with video, answer with audio only, or decline. Both users can end the call. Calls use WebRTC with SQLite-backed signaling and a public STUN server.
- **Group calls** remain available at `/calls`. Group membership is managed through messages.

### Test with two employees (same computer)

1. Stop the running `workhub.exe` before rebuilding (otherwise Windows may report `Permission denied` while linking).
2. Run `git pull origin main`, `cmake --build build-msys2 --parallel 1`, and `ctest --test-dir build-msys2 --output-on-failure`.
3. Start `.\build-msys2\workhub.exe`, open `http://127.0.0.1:18080/register`, and register two different employee accounts using two separate browser profiles.
4. From one profile go to `/messages`, choose the second employee, send a message, and check that it appears in the recipient's inbox. Open it in the second profile, click **Reply**, and send a response.
5. Click **Start video call** in that conversation. On the recipient's WorkHub dashboard or messages page, choose **Answer call**. Grant microphone/camera permissions on the call screen. End the call using **End call**.

**Limitations:** This is a development implementation, not production-ready video conferencing. The WorkHub server currently listens only on `127.0.0.1`; different computers cannot access it until WorkHub is deployed with secure HTTPS, proper authentication policies, and a publicly reachable signaling server. A TURN relay is needed for reliable calls across different networks, and a selective forwarding unit (SFU) is recommended for large group calls. Call invitations currently require the recipient to keep WorkHub open. No push notifications are implemented. Test and secure the application before using real employee information.


## View, listen to and download shared files inside WorkHub

In **Messages**, each supported attachment now has a **Listen**, **Watch**, or **View** action along with a separate **Download** option. On the **Files** page, employees see up to 250 of their own or shared attachments and may use the same actions. The in-app preview supports voice notes (`audio/webm`, `audio/ogg`, `audio/mp4`), video (`video/mp4`, `video/webm`), PDF, PNG/JPEG/WebP images, and plain-text documents. Previews are modal; close them to stop playback. Download forces an attachment response, while preview uses an inline, authenticated response. Files remain in `data/uploads/` and metadata in SQLite, not in Git.

Authorization is checked for every list, preview, and download request: only the uploader or an authorized conversation recipient/group member may open an attachment. The server does not expose an arbitrary filesystem path. Maximum upload size remains **5 MB**; large video uploads, Word document rendering, malware scanning, quotas and streaming/range support are not implemented. Word and Excel files can be uploaded, downloaded and revised, but require a separate compatible editor for actual document editing. Browser availability and supported codecs vary.

### Test attachments

1. Stop any running `workhub.exe`. In PowerShell from the repo root run `git pull origin main`, then `$env:Path = "C:\msys64\ucrt64\bin;$env:Path"` and `cmake --build build-msys2 --parallel 1`.
2. Start `.\build-msys2\workhub.exe` and sign in.
3. Open `/messages`, choose a colleague, attach a small PDF/image/audio/video/text file, and press Send.
4. Open the attachment with **View**, **Listen**, or **Watch** without leaving WorkHub. Press **Download** to save it to the computer.
5. Open `/files` and confirm that the same authorized attachment is listed and can be previewed or downloaded.

These changes are committed to the repository but have not been compiled or browser-tested on your Windows computer.

## Call history

WorkHub now displays private voice/video call history and group-call participation in the Calls and Employee Video Call pages. Metadata is stored in SQLite: colleague or group, call direction/type, time, call status, and the duration when timestamps are available. Missed calls are inferred after two minutes without an answer. No audio or video recordings are kept. Historical one-to-one calls made before this update may lack precise connection-duration metadata. Group-call durations rely on join/leave signals and may show an open session when a browser closes unexpectedly. Only the signed-in employee's own calls are returned by the call-history endpoint.

## Incoming message notifications

Signed-in employees now see an unread count beside **Messages** on the dashboard, Messages, Calls, Files and direct-call pages. While WorkHub is open, the browser checks the authenticated inbox every four seconds and shows an in-app alert when another colleague sends a new direct message, with a link to open that conversation. Already-read conversations do not trigger an alert on initial page load, and a conversation currently open on the Messages page is not interrupted. Employees on a secure HTTPS origin may click **Enable notifications** to opt into system/browser notifications when WorkHub is in a background tab. Browser notification permission is never requested automatically.

**Limitations:** This currently covers direct employee messages, not group chat alerts. Browser/OS notifications require HTTPS and permission, and depend on the website being open; these are not native push notifications and won't reliably alert a closed browser or sleeping phone. Notifications do not expose message text. Messages and unread indicators are private to the signed-in account. No external messaging service or push provider is used.


## Source code organization

The C++ collaboration backend is now separated into `src/collaboration/auth.cpp`, `messages.cpp`, `calls.cpp`, and `files.cpp`, registered by `src/collaboration.cpp`. Shared request/session/SQLite helpers are in `include/collaboration_internal.hpp`. The browser workspace uses `public/js/workspace.js` for shared utilities, plus `workspace-dashboard.js`, `workspace-messages.js`, `workspace-calls.js`, and `workspace-files.js` for individual screens.

See [Project structure](docs/PROJECT_STRUCTURE.md) for file ownership and maintenance notes. Empty placeholder files have been removed. Existing endpoints and page URLs have been preserved. This refactor has passed a structural route check and JavaScript syntax checks, but must be compiled and tested in your Windows environment.


## Updated workspace interface

WorkHub uses a unified light-grey responsive workspace design. The Dashboard shows quick links, recent messages and colleagues. The Messages page includes a contact search field, selected-conversation styling, a clearer message composer and a preview/download viewer. Calls and Files use consistent cards, labels and actions. Active navigation is indicated on each page, and the layout adapts to phone-width screens. No dark mode or decorative navigation icons are introduced.

To run the latest UI, stop `workhub.exe`, then `git pull origin main`, `cmake --build build-msys2 --parallel 1`, and `.\build-msys2\workhub.exe` from the project folder. Hard-refresh Chrome after upgrading to load the new CSS. The HTML IDs and API endpoints used by existing features are preserved. JavaScript syntax and key element presence were inspected, but the layout and full functions still need real-device testing.


## Company projects and uploads

WorkHub now has a **Projects** page at `/projects`, linked from the employee navigation and dashboard. Active signed-in employees can upload a company project title, description and optional attachment (Word, Excel, PDF, text, image and supported audio/video; up to 5 MB), and see a list of uploaded projects showing uploader and upload date/time. Supported attached files can be viewed or listened to in WorkHub or downloaded.

The records are stored in the local SQLite `company_projects` table and project attachments use the existing `attachments` storage. New projects are visible to **all signed-in active employees**; this is company-wide sharing, **not** restricted by project or department. Do not upload sensitive projects requiring private access until project membership/permissions are implemented. The existing Files page also lists company project documents.

An in-app notification checks for new company projects approximately every seven seconds while the website is open. Employees on an HTTPS origin may opt into browser notifications; this is **not** background mobile push notification when Chrome is closed. Uploading a project and its optional file is a two-step process; a failed project submission can leave an unattached file owned by the uploader.

To test: stop WorkHub, pull `main`, rebuild, sign in, open **Projects**, upload a project, then sign in as another employee to view the new project and download its file. Open WorkHub on both devices to test new-project alerts. Check that the uploader and upload time are displayed.

These changes were reviewed for API/route wiring and JavaScript syntax, but must still be compiled and tested on your Windows computer.


## Document editing and revisions

WorkHub supports **in-app text editing** for plain-text (`.txt`), CSV (`.csv`) and Markdown (`.md`) files. From the **Files**, **Messages**, or **Projects** page, choose **Edit / versions** next to an uploaded document, edit the text and choose **Save text revision**.

Uploads now also accept Microsoft Word (`.doc`, `.docx`), Excel (`.xls`, `.xlsx`), PowerPoint (`.ppt`, `.pptx`), PDF (`.pdf`), OpenDocument (`.odt`, `.ods`) and RTF (`.rtf`) files, in addition to supported audio, images and video. For Office, PDF and OpenDocument formats, use **Download latest**, make changes in a compatible desktop or mobile editor and **Save revised document** in WorkHub. WorkHub **does not yet contain a full in-browser Word/Excel/PDF editing engine**. To edit these proprietary/complex formats directly within a browser while preserving document formatting, a separately deployed solution such as ONLYOFFICE Docs or Collabora Online is needed, along with authenticated document-server integration.

### Saving, permissions and versions

- The uploaded original is never overwritten. Each successful save creates another version under `data/uploads/`, referenced from the SQLite `attachment_versions` table.
- The latest revision is displayed and downloaded from the existing file URL. The **Version history** list offers downloads of older revisions, including the original.
- Only the uploader can edit a message attachment. A document attached to a company project is editable by any authenticated employee, consistent with current company-wide project sharing. Recipients may view/download other shared files without changing them.
- WorkHub checks the previous version ID during save. If another colleague has saved first, the stale save returns **409 Conflict** and instructs the employee to reload. Editing is limited to 5 MB per revision.
- Versions, like the original files, are stored on the computer hosting WorkHub, **not in GitHub**. There is no malware scanning, file-type signature verification, document locking or simultaneous document editing yet. Do not upload sensitive company documents without adding project access controls.

### Testing the editor

1. Stop WorkHub, pull `main`, rebuild, and restart the application.
2. Upload a `.txt` file via Messages or Projects. Open **Edit / versions**, change the text, and save. Confirm you can download both the original and the latest revision.
3. Upload a small `.docx`, `.xlsx` or `.pdf`. Download it, edit it with a compatible application, then upload the revised file with the same extension. Confirm the latest revision can be downloaded.
4. Sign in with a second employee. Confirm that company project documents are editable, but private message attachments owned by the first employee are read-only.
5. Try saving an outdated version after another employee has made a change; WorkHub should reject it instead of silently overwriting their revision.

The routes and JavaScript have been reviewed for syntax and wiring, but Windows compilation and end-to-end editing tests must still be run on your computer.
