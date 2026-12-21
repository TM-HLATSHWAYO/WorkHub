
-- ==========================================
-- ANNOUNCEMENTS
-- ==========================================

CREATE TABLE announcements (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,

    title VARCHAR(255) NOT NULL,

    body TEXT NOT NULL,

    published_by BIGINT
        REFERENCES users(id) ON DELETE SET NULL,

    published_at TIMESTAMPTZ,

    created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

-- ==========================================
-- INDEXES
-- ==========================================

CREATE INDEX idx_announcements_published
ON announcements(published_at);

CREATE INDEX idx_announcements_publisher
ON announcements(published_by);
