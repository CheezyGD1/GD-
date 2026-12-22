CREATE TABLE IF NOT EXISTS players (
  id UUID PRIMARY KEY,
  display_name VARCHAR(24) NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  last_seen_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE IF NOT EXISTS races (
  id UUID PRIMARY KEY,
  status TEXT NOT NULL CHECK (status IN ('waiting','racing','finished','cancelled')),
  host_id UUID NOT NULL REFERENCES players(id),
  level_id BIGINT,
  level_name TEXT,
  max_players SMALLINT NOT NULL DEFAULT 8 CHECK (max_players BETWEEN 2 AND 8),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  started_at TIMESTAMPTZ,
  finished_at TIMESTAMPTZ,
  winner_id UUID REFERENCES players(id)
);
CREATE TABLE IF NOT EXISTS race_players (
  race_id UUID NOT NULL REFERENCES races(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id),
  progress SMALLINT NOT NULL DEFAULT 0 CHECK (progress BETWEEN 0 AND 100),
  best_progress SMALLINT NOT NULL DEFAULT 0 CHECK (best_progress BETWEEN 0 AND 100),
  attempts INTEGER NOT NULL DEFAULT 1,
  finish_place SMALLINT,
  joined_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  finished_at TIMESTAMPTZ,
  PRIMARY KEY (race_id, player_id)
);
CREATE INDEX IF NOT EXISTS races_waiting_idx ON races(status, created_at);
CREATE INDEX IF NOT EXISTS race_players_player_idx ON race_players(player_id);
