-- Run once on a fresh PostgreSQL database (for example: workhub).
-- This script is intended for development; do not re-run on populated databases.
\set ON_ERROR_STOP on
\echo 'Creating WorkHub development schema...'
\ir 01_users.sql
\ir 03_departments.sql
\ir 02_employees.sql
\ir 04_messages.sql
\ir 05_meetings.sql
\ir 06_calendar.sql
\ir 07_announcements.sql
\ir 08_audit_logs.sql
\ir 09_sessions.sql

-- Add columns required by the existing EmployeeAccountService.
ALTER TABLE users
    ADD COLUMN IF NOT EXISTS must_change_password BOOLEAN NOT NULL DEFAULT FALSE,
    ADD COLUMN IF NOT EXISTS temporary_password_expires_at TIMESTAMPTZ,
    ADD COLUMN IF NOT EXISTS created_by BIGINT REFERENCES users(id) ON DELETE SET NULL;

ALTER TABLE users ADD CONSTRAINT users_role_check
    CHECK (role IN ('admin', 'manager', 'employee'));
ALTER TABLE users ADD CONSTRAINT users_status_check
    CHECK (status IN ('active', 'pending_email', 'disabled'));

CREATE INDEX IF NOT EXISTS idx_employees_department ON employees(department_id);
CREATE INDEX IF NOT EXISTS idx_employees_manager ON employees(manager_id);
\echo 'WorkHub schema created.'
