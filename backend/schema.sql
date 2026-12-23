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


-- Race invitations
CREATE TABLE IF NOT EXISTS race_invites (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  race_id UUID NOT NULL REFERENCES races(id) ON DELETE CASCADE,
  sender_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  receiver_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  status TEXT NOT NULL DEFAULT 'pending' CHECK(status IN ('pending','accepted','declined','cancelled')),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  CHECK(sender_id <> receiver_id)
);
CREATE UNIQUE INDEX IF NOT EXISTS race_invites_pending_idx ON race_invites(race_id,receiver_id) WHERE status='pending';
CREATE INDEX IF NOT EXISTS race_invites_inbox_idx ON race_invites(receiver_id,status,created_at DESC);

-- Creator / Watch metadata. Media bytes are stored by an external HTTPS media provider.
CREATE TABLE IF NOT EXISTS creator_posts (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  title VARCHAR(100) NOT NULL,
  description VARCHAR(1000) NOT NULL DEFAULT '',
  media_url TEXT NOT NULL,
  media_type TEXT NOT NULL DEFAULT 'video' CHECK(media_type IN ('video','clip')),
  visibility TEXT NOT NULL DEFAULT 'public' CHECK(visibility IN ('public','unlisted')),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  removed_at TIMESTAMPTZ
);
CREATE INDEX IF NOT EXISTS creator_posts_feed_idx ON creator_posts(created_at DESC) WHERE removed_at IS NULL;
CREATE TABLE IF NOT EXISTS creator_post_likes (
  post_id UUID NOT NULL REFERENCES creator_posts(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(post_id,player_id)
);
CREATE TABLE IF NOT EXISTS creator_comments (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  post_id UUID NOT NULL REFERENCES creator_posts(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  body VARCHAR(500) NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS creator_comments_post_idx ON creator_comments(post_id,created_at DESC);
CREATE TABLE IF NOT EXISTS creator_follows (
  follower_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  creator_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(follower_id,creator_id),
  CHECK(follower_id <> creator_id)
);
CREATE TABLE IF NOT EXISTS creator_saves (
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  post_id UUID NOT NULL REFERENCES creator_posts(id) ON DELETE CASCADE,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(player_id,post_id)
);
CREATE TABLE IF NOT EXISTS creator_reports (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  reporter_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  post_id UUID NOT NULL REFERENCES creator_posts(id) ON DELETE CASCADE,
  reason VARCHAR(300) NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  UNIQUE(reporter_id,post_id)
);

-- Ordered editor collaboration operations with optimistic revision checks.
CREATE TABLE IF NOT EXISTS editor_sessions (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  owner_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  name VARCHAR(100) NOT NULL DEFAULT 'Untitled collaboration',
  level_id BIGINT,
  status TEXT NOT NULL DEFAULT 'open' CHECK(status IN ('open','closed')),
  revision BIGINT NOT NULL DEFAULT 0,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE IF NOT EXISTS editor_session_members (
  session_id UUID NOT NULL REFERENCES editor_sessions(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  role TEXT NOT NULL DEFAULT 'viewer' CHECK(role IN ('owner','editor','viewer')),
  joined_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(session_id,player_id)
);
CREATE TABLE IF NOT EXISTS editor_operations (
  id BIGSERIAL PRIMARY KEY,
  session_id UUID NOT NULL REFERENCES editor_sessions(id) ON DELETE CASCADE,
  revision BIGINT NOT NULL,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  operation JSONB NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  UNIQUE(session_id,revision)
);
CREATE INDEX IF NOT EXISTS editor_operations_timeline_idx ON editor_operations(session_id,revision);

-- Live directory metadata. A media transport/provider is still required for actual broadcasting.
CREATE TABLE IF NOT EXISTS live_sessions (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  host_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  party_id UUID REFERENCES parties(id) ON DELETE SET NULL,
  title VARCHAR(100) NOT NULL,
  status TEXT NOT NULL DEFAULT 'live' CHECK(status IN ('live','ended')),
  playback_url TEXT,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  ended_at TIMESTAMPTZ
);
CREATE TABLE IF NOT EXISTS live_viewers (
  session_id UUID NOT NULL REFERENCES live_sessions(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  joined_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(session_id,player_id)
);

ALTER TABLE players ADD COLUMN IF NOT EXISTS status_message VARCHAR(80) NOT NULL DEFAULT '';
ALTER TABLE players ADD COLUMN IF NOT EXISTS activity VARCHAR(24) NOT NULL DEFAULT 'online';
ALTER TABLE players ADD COLUMN IF NOT EXISTS profile_visibility VARCHAR(12) NOT NULL DEFAULT 'friends';
ALTER TABLE players ADD COLUMN IF NOT EXISTS current_level_id BIGINT;

CREATE TABLE IF NOT EXISTS creator_playlists (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  owner_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  title VARCHAR(80) NOT NULL,
  description VARCHAR(500) NOT NULL DEFAULT '',
  visibility TEXT NOT NULL DEFAULT 'public' CHECK(visibility IN ('public','unlisted')),
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE TABLE IF NOT EXISTS creator_playlist_posts (
  playlist_id UUID NOT NULL REFERENCES creator_playlists(id) ON DELETE CASCADE,
  post_id UUID NOT NULL REFERENCES creator_posts(id) ON DELETE CASCADE,
  position INTEGER NOT NULL DEFAULT 0,
  added_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY(playlist_id,post_id)
);
CREATE INDEX IF NOT EXISTS creator_playlist_posts_order_idx ON creator_playlist_posts(playlist_id,position,added_at);

-- Persistent chat for editor collaboration rooms.

CREATE TABLE IF NOT EXISTS editor_session_chat (
  id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
  session_id UUID NOT NULL REFERENCES editor_sessions(id) ON DELETE CASCADE,
  player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
  body VARCHAR(500) NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS editor_session_chat_timeline_idx ON editor_session_chat(session_id,created_at DESC);
