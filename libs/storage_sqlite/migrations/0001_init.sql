-- DramaEditor library format 1
--
-- One editable source of truth per library: library.sqlite3. Thumbnails,
-- waveforms and probes are regenerable and live under cache/.
--
-- Every table carries UUID primary keys (stored as canonical lowercase text so
-- they sort the same way they do in C++). Project-absolute time is an int64
-- frame index on a half-open interval; nothing here stores seconds.

PRAGMA foreign_keys = ON;

CREATE TABLE libraries (
    id            TEXT PRIMARY KEY,
    name          TEXT NOT NULL,
    created_at    TEXT NOT NULL,
    schema_major  INTEGER NOT NULL DEFAULT 1
);

CREATE TABLE events (
    id            TEXT PRIMARY KEY,
    library_id    TEXT NOT NULL REFERENCES libraries(id) ON DELETE CASCADE,
    name          TEXT NOT NULL,
    created_at    TEXT NOT NULL,
    revision      INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE projects (
    id            TEXT PRIMARY KEY,
    event_id      TEXT NOT NULL REFERENCES events(id) ON DELETE CASCADE,
    name          TEXT NOT NULL,
    revision      INTEGER NOT NULL DEFAULT 0,
    fps_num       INTEGER NOT NULL,
    fps_den       INTEGER NOT NULL,
    width         INTEGER NOT NULL,
    height        INTEGER NOT NULL,
    color_spec    TEXT NOT NULL DEFAULT 'rec709',
    audio_rate    INTEGER NOT NULL DEFAULT 48000,
    created_at    TEXT NOT NULL,
    CHECK (fps_num > 0 AND fps_den > 0),
    CHECK (width > 0 AND height > 0)
);

CREATE TABLE assets (
    id              TEXT PRIMARY KEY,
    library_id      TEXT NOT NULL REFERENCES libraries(id) ON DELETE CASCADE,
    uri             TEXT NOT NULL,          -- relative when inside the library
    byte_size       INTEGER NOT NULL DEFAULT 0,
    mtime_ns        INTEGER NOT NULL DEFAULT 0,
    quick_fingerprint TEXT,
    state           TEXT NOT NULL DEFAULT 'unprobed',  -- online|offline|unprobed
    probe_state     TEXT NOT NULL DEFAULT 'pending',
    asset_origin    TEXT,
    created_at      TEXT NOT NULL
);

CREATE TABLE streams (
    id            TEXT PRIMARY KEY,
    asset_id      TEXT NOT NULL REFERENCES assets(id) ON DELETE CASCADE,
    stream_index  INTEGER NOT NULL,
    kind          TEXT NOT NULL,            -- video|audio|subtitle|data
    time_base_num INTEGER NOT NULL,
    time_base_den INTEGER NOT NULL,
    start_pts     INTEGER NOT NULL DEFAULT 0,
    duration      INTEGER,
    rotation      INTEGER NOT NULL DEFAULT 0,
    pixel_format  TEXT,
    width         INTEGER,
    height        INTEGER,
    sample_rate   INTEGER,
    channels      INTEGER,
    UNIQUE (asset_id, stream_index)
);

CREATE TABLE event_assets (
    event_id   TEXT NOT NULL REFERENCES events(id) ON DELETE CASCADE,
    asset_id   TEXT NOT NULL REFERENCES assets(id) ON DELETE CASCADE,
    PRIMARY KEY (event_id, asset_id)
);

-- Primary story line. ordinal is a stable order key, never a frame position:
-- positions are the prefix sum of lengths and are computed, not stored.
CREATE TABLE segments (
    id            TEXT PRIMARY KEY,
    project_id    TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    ordinal       INTEGER NOT NULL,
    kind          TEXT NOT NULL,            -- clip|gap
    asset_id      TEXT REFERENCES assets(id) ON DELETE RESTRICT,
    stream_index  INTEGER,
    source_in     INTEGER,
    source_length INTEGER,
    length_frames INTEGER NOT NULL CHECK (length_frames > 0),
    role_id       TEXT,
    gain_db       REAL NOT NULL DEFAULT 0.0 CHECK (gain_db BETWEEN -60.0 AND 12.0),
    muted         INTEGER NOT NULL DEFAULT 0,
    name          TEXT NOT NULL DEFAULT '',
    UNIQUE (project_id, ordinal),
    CHECK (kind IN ('clip', 'gap')),
    CHECK (kind = 'gap' OR (asset_id IS NOT NULL AND source_in >= 0 AND source_length > 0))
);

CREATE INDEX idx_segments_project_ordinal ON segments(project_id, ordinal);

CREATE TABLE connected_clips (
    id                 TEXT PRIMARY KEY,
    project_id         TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    host_segment_id    TEXT NOT NULL REFERENCES segments(id) ON DELETE CASCADE,
    host_offset_frames INTEGER NOT NULL CHECK (host_offset_frames >= 0),
    child_offset_frames INTEGER NOT NULL CHECK (child_offset_frames >= 0),
    asset_id           TEXT NOT NULL REFERENCES assets(id) ON DELETE RESTRICT,
    stream_index       INTEGER NOT NULL DEFAULT 0,
    source_in          INTEGER NOT NULL CHECK (source_in >= 0),
    source_length      INTEGER NOT NULL CHECK (source_length > 0),
    length_frames      INTEGER NOT NULL CHECK (length_frames > 0),
    role_id            TEXT,
    z_order            INTEGER NOT NULL DEFAULT 0,
    gain_db            REAL NOT NULL DEFAULT 0.0 CHECK (gain_db BETWEEN -60.0 AND 12.0),
    muted              INTEGER NOT NULL DEFAULT 0,
    name               TEXT NOT NULL DEFAULT ''
);

CREATE INDEX idx_connected_host ON connected_clips(host_segment_id);

CREATE TABLE roles (
    id         TEXT PRIMARY KEY,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name       TEXT NOT NULL,
    category   TEXT NOT NULL CHECK (category IN ('dialogue','music','effects','video')),
    muted      INTEGER NOT NULL DEFAULT 0,
    UNIQUE (project_id, name)
);

CREATE TABLE markers (
    id         TEXT PRIMARY KEY,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    frame      INTEGER NOT NULL CHECK (frame >= 0),
    text       TEXT NOT NULL DEFAULT ''
);

-- Single caption track in P0: overlap is rejected by a trigger as well as by
-- the domain, because a corrupted file must not load into an overlapping state.
CREATE TABLE captions (
    id           TEXT PRIMARY KEY,
    project_id   TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    begin_frame  INTEGER NOT NULL CHECK (begin_frame >= 0),
    end_frame    INTEGER NOT NULL CHECK (end_frame > begin_frame),
    language     TEXT NOT NULL DEFAULT 'zh',
    text         TEXT NOT NULL DEFAULT ''
);

CREATE INDEX idx_captions_project_begin ON captions(project_id, begin_frame);

CREATE TABLE history (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id    TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    revision      INTEGER NOT NULL,
    command_kind  TEXT NOT NULL,
    patch_forward TEXT NOT NULL,   -- JSON: timeline delta to apply
    patch_backward TEXT NOT NULL,  -- JSON: timeline delta to revert
    author        TEXT NOT NULL,
    created_at    TEXT NOT NULL
);

CREATE TABLE idempotency (
    caller      TEXT NOT NULL,
    scope_id    TEXT NOT NULL,
    tool        TEXT NOT NULL,
    request_id  TEXT NOT NULL,
    digest      TEXT NOT NULL,
    result      TEXT NOT NULL,     -- JSON receipt
    created_at  TEXT NOT NULL,
    PRIMARY KEY (caller, scope_id, tool, request_id)
);

CREATE TABLE jobs (
    id           TEXT PRIMARY KEY,
    project_id   TEXT REFERENCES projects(id) ON DELETE CASCADE,
    kind         TEXT NOT NULL,    -- import|export|thumbnail|ai
    state        TEXT NOT NULL,    -- queued|running|succeeded|failed|cancelled|needs_review
    stage        TEXT NOT NULL DEFAULT '',
    progress     REAL NOT NULL DEFAULT 0.0,
    output_handle TEXT,
    error_code   TEXT,
    error_message TEXT,
    snapshot_revision INTEGER,
    created_at   TEXT NOT NULL,
    updated_at   TEXT NOT NULL
);

CREATE TABLE audit (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    actor      TEXT NOT NULL,
    scope_id   TEXT NOT NULL,
    action     TEXT NOT NULL,
    revision   INTEGER,
    result     TEXT NOT NULL,
    created_at TEXT NOT NULL
);

-- Caption overlap guard (half-open intervals must not intersect).
CREATE TRIGGER captions_no_overlap_insert
BEFORE INSERT ON captions
BEGIN
    SELECT RAISE(ABORT, 'caption overlap')
    WHERE EXISTS (
        SELECT 1 FROM captions c
        WHERE c.project_id = NEW.project_id
          AND NEW.begin_frame < c.end_frame
          AND c.begin_frame < NEW.end_frame
    );
END;
