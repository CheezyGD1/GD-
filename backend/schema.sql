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

CREATE TABLE IF NOT EXISTS friendships (
  player_a UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  player_b UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY (player_a, player_b),
  CHECK (player_a < player_b)
);
CREATE TABLE IF NOT EXISTS friend_requests (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  sender_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  receiver_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  status TEXT NOT NULL DEFAULT 'pending' CHECK (status IN ('pending','accepted','declined','cancelled')),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  CHECK (sender_id <> receiver_id)
);
CREATE INDEX IF NOT EXISTS friend_requests_inbox_idx ON friend_requests(receiver_id, status, created_at DESC);
CREATE INDEX IF NOT EXISTS friend_requests_outbox_idx ON friend_requests(sender_id, status, created_at DESC);

CREATE TABLE IF NOT EXISTS parties (
  id UUID PRIMARY KEY,
  name VARCHAR(32) NOT NULL,
  owner_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE IF NOT EXISTS party_members (
  party_id UUID NOT NULL REFERENCES parties(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  role TEXT NOT NULL DEFAULT 'member' CHECK (role IN ('owner','moderator','member')),
  joined_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY (party_id,player_id)
);
CREATE TABLE IF NOT EXISTS party_invites (
  id UUID PRIMARY KEY,
  party_id UUID NOT NULL REFERENCES parties(id) ON DELETE CASCADE,
  sender_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  receiver_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  status TEXT NOT NULL DEFAULT 'pending' CHECK (status IN ('pending','accepted','declined','cancelled')),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  CHECK (sender_id <> receiver_id)
);
CREATE UNIQUE INDEX IF NOT EXISTS party_invites_pending_idx ON party_invites(party_id,receiver_id) WHERE status='pending';
CREATE TABLE IF NOT EXISTS party_messages (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  party_id UUID NOT NULL REFERENCES parties(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  body VARCHAR(500) NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS party_messages_timeline_idx ON party_messages(party_id,created_at DESC);
CREATE TABLE IF NOT EXISTS notifications (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  type VARCHAR(32) NOT NULL,
  title VARCHAR(100) NOT NULL,
  body VARCHAR(500) NOT NULL DEFAULT '',
  reference_id UUID,
  read_at TIMESTAMPTZ,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS notifications_inbox_idx ON notifications(player_id,created_at DESC);
