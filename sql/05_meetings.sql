
-- ==========================================
-- MEETINGS
-- ==========================================

CREATE TABLE meetings (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    title VARCHAR(255) NOT NULL,
    description TEXT,

    host_id BIGINT
        REFERENCES users(id) ON DELETE SET NULL,

    meeting_date TIMESTAMPTZ NOT NULL,

    meeting_status VARCHAR(30) NOT NULL DEFAULT 'scheduled'
        CHECK (
            meeting_status IN (
                'scheduled',
                'live',
                'completed',
                'cancelled'
            )
        ),

    created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

-- ==========================================
-- MEETING PARTICIPANTS
-- ==========================================

CREATE TABLE meeting_participants (
    meeting_id BIGINT NOT NULL
        REFERENCES meetings(id) ON DELETE CASCADE,

    user_id BIGINT NOT NULL
        REFERENCES users(id) ON DELETE CASCADE,

    attendance_status VARCHAR(30) NOT NULL DEFAULT 'invited'
        CHECK (
            attendance_status IN (
                'invited',
                'accepted',
                'declined',
                'attended',
                'absent'
            )
        ),

    PRIMARY KEY (meeting_id, user_id)
);

-- ==========================================
-- INDEXES
-- ==========================================

CREATE INDEX idx_meetings_date
ON meetings(meeting_date);

CREATE INDEX idx_meetings_host
ON meetings(host_id);

CREATE INDEX idx_meeting_participants_user
ON meeting_participants(user_id);
