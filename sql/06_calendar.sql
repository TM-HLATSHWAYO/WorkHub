
-- ==========================================
-- CALENDAR EVENTS
-- ==========================================

CREATE TABLE events (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,

    title VARCHAR(255) NOT NULL,

    description TEXT,

    event_date TIMESTAMPTZ NOT NULL,

    end_date TIMESTAMPTZ,

    created_by BIGINT
        REFERENCES users(id) ON DELETE SET NULL,

    created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),

    CHECK (
        end_date IS NULL OR end_date >= event_date
    )
);

-- ==========================================
-- INDEXES
-- ==========================================

CREATE INDEX idx_events_date
ON events(event_date);

CREATE INDEX idx_events_creator
ON events(created_by);
