
-- ==========================================
-- MESSAGES
-- ==========================================

CREATE TABLE messages (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    sender_id BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    subject VARCHAR(255) NOT NULL,
    body TEXT NOT NULL,
    created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

-- ==========================================
-- MESSAGE RECIPIENTS
-- ==========================================

CREATE TABLE message_recipients (
    message_id BIGINT NOT NULL
        REFERENCES messages(id) ON DELETE CASCADE,

    recipient_id BIGINT NOT NULL
        REFERENCES users(id) ON DELETE CASCADE,

    is_read BOOLEAN NOT NULL DEFAULT FALSE,
    read_at TIMESTAMPTZ,

    PRIMARY KEY (message_id, recipient_id)
);

-- ==========================================
-- INDEXES
-- ==========================================

CREATE INDEX idx_messages_sender
ON messages(sender_id);

CREATE INDEX idx_message_recipients_user
ON message_recipients(recipient_id);
