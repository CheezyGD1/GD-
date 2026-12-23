import express from "express";
import cors from "cors";
import jwt from "jsonwebtoken";
import pg from "pg";
import { createServer } from "node:http";
import { randomUUID } from "node:crypto";
import { WebSocketServer } from "ws";
import { S3Client, PutObjectCommand, GetObjectCommand } from "@aws-sdk/client-s3";
import { getSignedUrl } from "@aws-sdk/s3-request-presigner";

const { Pool } = pg;
const app = express();
const server = createServer(app);
const wss = new WebSocketServer({ noServer: true });
const pool = new Pool({ connectionString: process.env.DATABASE_URL, ssl: { rejectUnauthorized: false }, max: 5 });
const PORT = Number(process.env.PORT || 10000);
const JWT_SECRET = process.env.JWT_SECRET;
const MEDIA_BUCKET = process.env.MEDIA_BUCKET || "";
const mediaReady = Boolean(process.env.AWS_ACCESS_KEY_ID && process.env.AWS_SECRET_ACCESS_KEY && process.env.AWS_ENDPOINT_URL_S3 && MEDIA_BUCKET);
const s3 = mediaReady ? new S3Client({region:process.env.AWS_REGION||"us-east-2",endpoint:process.env.AWS_ENDPOINT_URL_S3,forcePathStyle:true,credentials:{accessKeyId:process.env.AWS_ACCESS_KEY_ID,secretAccessKey:process.env.AWS_SECRET_ACCESS_KEY}}) : null;
if (!process.env.DATABASE_URL || !JWT_SECRET) throw new Error("DATABASE_URL and JWT_SECRET are required");

app.use(cors({ origin: process.env.ALLOWED_ORIGIN?.split(",") || "*"}));
app.use(express.json({ limit: "2mb" }));

const asyncRoute = fn => (req, res, next) => Promise.resolve(fn(req, res, next)).catch(next);
function issueToken(player) {
  return jwt.sign({ sub: player.id, name: player.display_name }, JWT_SECRET, { expiresIn: "30d", issuer: "gdplus" });
}
function auth(req, res, next) {
  const token = (req.headers.authorization || "").replace(/^Bearer /i, "");
  try {
    req.player = jwt.verify(token, JWT_SECRET, { issuer: "gdplus" });
    pool.query("UPDATE players SET last_seen_at=now() WHERE id=$1", [req.player.sub]).catch(err => console.error("presence update failed", err));
    next();
  } catch { res.status(401).json({ error: "Sign in to GD+ again." }); }
}
async function playerFrom(req) {
  const result = await pool.query("SELECT id, display_name FROM players WHERE id=$1", [req.player.sub]);
  return result.rows[0];
}
async function raceSnapshot(raceId) {
  const result = await pool.query(`
    SELECT r.id, r.status, r.host_id, r.winner_id, r.level_id, r.level_name, r.max_players, r.started_at,
      rp.player_id, p.display_name, rp.progress, rp.best_progress, rp.attempts,
      rp.finish_place, rp.finished_at
    FROM races r JOIN race_players rp ON rp.race_id=r.id
    JOIN players p ON p.id=rp.player_id WHERE r.id=$1
    ORDER BY rp.joined_at ASC`, [raceId]);
  if (!result.rowCount) return null;
  const first = result.rows[0];
  return { id:first.id, status:first.status, hostId:first.host_id, winnerId:first.winner_id, levelId:first.level_id,
    levelName:first.level_name, maxPlayers:first.max_players,
    startAtMs:first.started_at ? new Date(first.started_at).getTime() : null,
    players:result.rows.map(x=>({id:x.player_id,name:x.display_name,progress:x.progress,
      bestProgress:x.best_progress,attempts:x.attempts,place:x.finish_place,finished:!!x.finished_at})) };
}
function broadcast(raceId, event, data) {
  const message = JSON.stringify({ event, data });
  for (const client of wss.clients) if (client.readyState === 1 && client.raceId === raceId) client.send(message);
}
function broadcastParty(partyId, event, data) {
  const message = JSON.stringify({ event, data });
  for (const client of wss.clients) if (client.readyState === 1 && client.partyId === partyId) client.send(message);
}
function broadcastEditor(sessionId, event, data) {
  const message = JSON.stringify({ event, data });
  for (const client of wss.clients) if (client.readyState === 1 && client.editorSessionId === sessionId) client.send(message);
}
function broadcastLive(sessionId, event, data, except = null) {
  const message = JSON.stringify({ event, data });
  for (const client of wss.clients) if (client !== except && client.readyState === 1 && client.liveSessionId === sessionId) client.send(message);
}

app.get("/healthz", (_req,res)=>res.json({ok:true,service:"gdplus-race",version:"0.1.0"}));
app.post("/v1/session", asyncRoute(async(req,res)=>{
  const name = String(req.body?.displayName || "Player").trim().replace(/[^\p{L}\p{N}_ -]/gu,"").slice(0,24) || "Player";
  const requestedId = typeof req.body?.playerId === "string" && /^[0-9a-f-]{36}$/i.test(req.body.playerId) ? req.body.playerId : randomUUID();
  const result = await pool.query(`INSERT INTO players(id,display_name) VALUES($1,$2)
    ON CONFLICT(id) DO UPDATE SET display_name=EXCLUDED.display_name,last_seen_at=now()
    RETURNING id,display_name`,[requestedId,name]);
  res.json({ player:result.rows[0], token:issueToken(result.rows[0]) });
}));
app.get("/v1/me",auth,asyncRoute(async(req,res)=>res.json({player:await playerFrom(req)})));
app.patch("/v1/me/profile",auth,asyncRoute(async(req,res)=>{
  const displayName=req.body?.displayName===undefined?null:String(req.body.displayName).trim().replace(/[^A-Za-z0-9_ -]/g,"").slice(0,24);
  const statusMessage=String(req.body?.statusMessage||"").trim().slice(0,80);
  const visibility=["public","friends","private"].includes(req.body?.visibility)?req.body.visibility:"friends";
  if(displayName!==null&&displayName.length<2)return res.status(400).json({error:"Display name must be at least 2 characters."});
  const result=await pool.query("UPDATE players SET display_name=COALESCE($2,display_name),status_message=$3,profile_visibility=$4 WHERE id=$1 RETURNING id,display_name,status_message,profile_visibility,activity,current_level_id",[req.player.sub,displayName,statusMessage,visibility]);
  res.json({profile:result.rows[0]});
}));
app.patch("/v1/me/presence",auth,asyncRoute(async(req,res)=>{
  const allowed=["online","building","racing","recording","watching","away"];
  const activity=allowed.includes(req.body?.activity)?req.body.activity:"online";
  const levelId=Number(req.body?.levelId);
  await pool.query("UPDATE players SET activity=$2,current_level_id=$3,last_seen_at=now() WHERE id=$1",[req.player.sub,activity,Number.isSafeInteger(levelId)&&levelId>0?levelId:null]);
  res.json({ok:true,activity});
}));
app.get("/v1/players/:id/profile",auth,asyncRoute(async(req,res)=>{
  const friend=await pool.query("SELECT 1 FROM friendships WHERE player_a=LEAST($1::uuid,$2::uuid) AND player_b=GREATEST($1::uuid,$2::uuid)",[req.player.sub,req.params.id]);
  const result=await pool.query("SELECT id,display_name,status_message,profile_visibility,activity,current_level_id,last_seen_at FROM players WHERE id=$1",[req.params.id]);
  if(!result.rowCount)return res.status(404).json({error:"Player not found."});
  const profile=result.rows[0];
  if(profile.profile_visibility==="private"&&req.player.sub!==req.params.id)return res.status(403).json({error:"This profile is private."});
  if(profile.profile_visibility==="friends"&&!friend.rowCount&&req.player.sub!==req.params.id)return res.status(403).json({error:"Add this player as a friend to view their profile."});
  res.json({profile:{...profile,online:Date.now()-new Date(profile.last_seen_at).getTime()<90000}});
}));
app.get("/v1/players/search",auth,asyncRoute(async(req,res)=>{
  const query=String(req.query.q||"").trim().slice(0,24);
  if(query.length<2)return res.json({players:[]});
  const result=await pool.query(`SELECT id,display_name,last_seen_at FROM players
    WHERE id<>$1 AND display_name ILIKE $2 ORDER BY last_seen_at DESC LIMIT 15`,
    [req.player.sub, `%${query}%`]);
  res.json({players:result.rows.map(p=>({id:p.id,name:p.display_name,online:Date.now()-new Date(p.last_seen_at).getTime()<90000}))});
}));
app.get("/v1/friends",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query(`SELECT p.id,p.display_name,p.last_seen_at,p.status_message,p.activity
    FROM friendships f JOIN players p ON p.id=CASE WHEN f.player_a=$1 THEN f.player_b ELSE f.player_a END
    WHERE f.player_a=$1 OR f.player_b=$1 ORDER BY (p.last_seen_at > now() - interval '90 seconds') DESC, p.display_name`,[req.player.sub]);
  const incoming=await pool.query(`SELECT fr.id,p.id AS player_id,p.display_name
    FROM friend_requests fr JOIN players p ON p.id=fr.sender_id
    WHERE fr.receiver_id=$1 AND fr.status='pending' ORDER BY fr.created_at DESC`,[req.player.sub]);
  const outgoing=await pool.query(`SELECT fr.id,p.id AS player_id,p.display_name
    FROM friend_requests fr JOIN players p ON p.id=fr.receiver_id
    WHERE fr.sender_id=$1 AND fr.status='pending' ORDER BY fr.created_at DESC`,[req.player.sub]);
  res.json({friends:result.rows.map(p=>({id:p.id,name:p.display_name,online:Date.now()-new Date(p.last_seen_at).getTime()<90000,lastSeen:p.last_seen_at,statusMessage:p.status_message,activity:p.activity})),incoming:incoming.rows,outgoing:outgoing.rows});
}));
app.post("/v1/friends/requests",auth,asyncRoute(async(req,res)=>{
  const target=String(req.body?.playerId||"");
  if(!/^[0-9a-f-]{36}$/i.test(target)||target===req.player.sub)return res.status(400).json({error:"Enter a valid player ID."});
  const exists=await pool.query("SELECT 1 FROM players WHERE id=$1",[target]);
  if(!exists.rowCount)return res.status(404).json({error:"Player not found."});
  const already=await pool.query("SELECT 1 FROM friendships WHERE player_a=LEAST($1::uuid,$2::uuid) AND player_b=GREATEST($1::uuid,$2::uuid)",[req.player.sub,target]);
  if(already.rowCount)return res.status(409).json({error:"You are already friends."});
  const prior=await pool.query(`SELECT id,status FROM friend_requests
    WHERE ((sender_id=$1 AND receiver_id=$2) OR (sender_id=$2 AND receiver_id=$1))
    AND status='pending' LIMIT 1`,[req.player.sub,target]);
  if(prior.rowCount)return res.status(409).json({error:"A pending request already exists."});
  const result=await pool.query(`INSERT INTO friend_requests(sender_id,receiver_id)
    VALUES($1,$2) RETURNING id`,[req.player.sub,target]);
  await pool.query(`INSERT INTO notifications(player_id,type,title,body,reference_id)
    VALUES($1,'friend_request','Friend request','You received a GD+ friend request.',$2)`,[target,result.rows[0].id]);
  res.status(201).json({requestId:result.rows[0].id});
}));
app.post("/v1/friends/requests/:id/accept",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const request=await client.query(`SELECT sender_id,receiver_id FROM friend_requests
      WHERE id=$1 AND receiver_id=$2 AND status='pending' FOR UPDATE`,[req.params.id,req.player.sub]);
    if(!request.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Request not found."});}
    const {sender_id,receiver_id}=request.rows[0];
    await client.query("INSERT INTO friendships(player_a,player_b) VALUES(LEAST($1::uuid,$2::uuid),GREATEST($1::uuid,$2::uuid)) ON CONFLICT DO NOTHING",[sender_id,receiver_id]);
    await client.query("UPDATE friend_requests SET status='accepted',updated_at=now() WHERE id=$1",[req.params.id]);
    await client.query(`INSERT INTO notifications(player_id,type,title,body,reference_id)
      VALUES($1,'friend_accepted','Friend request accepted','Your GD+ friend request was accepted.',$2)`,[sender_id,req.params.id]);
    await client.query("COMMIT");
    res.json({ok:true});
  }catch(err){await client.query("ROLLBACK");throw err;}finally{client.release();}
}));
app.post("/v1/friends/requests/:id/decline",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE friend_requests SET status='declined',updated_at=now() WHERE id=$1 AND receiver_id=$2 AND status='pending' RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(404).json({error:"Request not found."});
  res.json({ok:true});
}));
app.delete("/v1/friends/:playerId",auth,asyncRoute(async(req,res)=>{
  const target=req.params.playerId;
  await pool.query("DELETE FROM friendships WHERE player_a=LEAST($1::uuid,$2::uuid) AND player_b=GREATEST($1::uuid,$2::uuid)",[req.player.sub,target]);
  res.json({ok:true});
}));
async function requirePartyMember(partyId, playerId) {
  const result=await pool.query("SELECT role FROM party_members WHERE party_id=$1 AND player_id=$2",[partyId,playerId]);
  return result.rows[0] || null;
}
app.post("/v1/parties",auth,asyncRoute(async(req,res)=>{
  const name=String(req.body?.name||"").trim().slice(0,32);
  if(!name)return res.status(400).json({error:"Party name is required."});
  const id=randomUUID();
  await pool.query("INSERT INTO parties(id,name,owner_id) VALUES($1,$2,$3)",[id,name,req.player.sub]);
  await pool.query("INSERT INTO party_members(party_id,player_id,role) VALUES($1,$2,'owner')",[id,req.player.sub]);
  res.status(201).json({party:{id,name,ownerId:req.player.sub,members:[{id:req.player.sub,role:"owner"}]}});
}));
app.get("/v1/parties/me",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query(`SELECT p.id,p.name,p.owner_id,pm.role,
    (SELECT count(*)::int FROM party_members allm WHERE allm.party_id=p.id) AS member_count
    FROM party_members pm JOIN parties p ON p.id=pm.party_id
    WHERE pm.player_id=$1 ORDER BY p.updated_at DESC`,[req.player.sub]);
  res.json({parties:result.rows});
}));
app.get("/v1/parties/:id/members",auth,asyncRoute(async(req,res)=>{
  if(!await requirePartyMember(req.params.id,req.player.sub))return res.status(403).json({error:"Join the party to view its members."});
  const result=await pool.query(`SELECT p.id,p.display_name AS name,pm.role,
    (p.last_seen_at>now()-interval '90 seconds') AS online,
    (pm.player_id=pt.owner_id) AS is_owner
    FROM party_members pm JOIN players p ON p.id=pm.player_id
    JOIN parties pt ON pt.id=pm.party_id
    WHERE pm.party_id=$1 ORDER BY CASE pm.role WHEN 'owner' THEN 0 WHEN 'moderator' THEN 1 ELSE 2 END,pm.joined_at`,[req.params.id]);
  res.json({members:result.rows});
}));
app.post("/v1/parties/:id/invites",auth,asyncRoute(async(req,res)=>{
  const member=await requirePartyMember(req.params.id,req.player.sub);
  if(!member||!["owner","moderator"].includes(member.role))return res.status(403).json({error:"Only party owners and moderators can invite."});
  const target=String(req.body?.playerId||"");
  if(!/^[0-9a-f-]{36}$/i.test(target))return res.status(400).json({error:"Enter a valid player ID."});
  const player=await pool.query("SELECT id FROM players WHERE id=$1",[target]);
  if(!player.rowCount)return res.status(404).json({error:"Player not found."});
  const existing=await pool.query("SELECT 1 FROM party_members WHERE party_id=$1 AND player_id=$2",[req.params.id,target]);
  if(existing.rowCount)return res.status(409).json({error:"Player is already in this party."});
  const inviteId=randomUUID();
  await pool.query("INSERT INTO party_invites(id,party_id,sender_id,receiver_id) VALUES($1,$2,$3,$4)",[inviteId,req.params.id,req.player.sub,target]);
  await pool.query("INSERT INTO notifications(player_id,type,title,body,reference_id) VALUES($1,'party_invite','Party invitation',$2,$3)",[target,"You were invited to a GD+ party.",inviteId]);
  res.status(201).json({inviteId});
}));
app.get("/v1/party-invites",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query(`SELECT i.id,i.party_id,p.name,i.sender_id,s.display_name AS sender_name,i.created_at
    FROM party_invites i JOIN parties p ON p.id=i.party_id JOIN players s ON s.id=i.sender_id
    WHERE i.receiver_id=$1 AND i.status='pending' ORDER BY i.created_at DESC`,[req.player.sub]);
  res.json({invites:result.rows});
}));
app.post("/v1/party-invites/:id/accept",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const invite=await client.query("SELECT party_id FROM party_invites WHERE id=$1 AND receiver_id=$2 AND status='pending' FOR UPDATE",[req.params.id,req.player.sub]);
    if(!invite.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Invite not found."});}
    const partyId=invite.rows[0].party_id;
    const capacity=await client.query("SELECT count(*)::int AS n FROM party_members WHERE party_id=$1",[partyId]);
    if(capacity.rows[0].n>=8){await client.query("ROLLBACK");return res.status(409).json({error:"Party is full."});}
    await client.query("INSERT INTO party_members(party_id,player_id,role) VALUES($1,$2,'member') ON CONFLICT DO NOTHING",[partyId,req.player.sub]);
    await client.query("UPDATE party_invites SET status='accepted',updated_at=now() WHERE id=$1",[req.params.id]);
    await client.query("COMMIT");
    res.json({ok:true,partyId});
  }catch(err){await client.query("ROLLBACK");throw err;}finally{client.release();}
}));
app.post("/v1/party-invites/:id/decline",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE party_invites SET status='declined',updated_at=now() WHERE id=$1 AND receiver_id=$2 AND status='pending' RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(404).json({error:"Invite not found."});
  res.json({ok:true});
}));

app.patch("/v1/parties/:id/members/:playerId/role",auth,asyncRoute(async(req,res)=>{
  const role=String(req.body?.role||"");
  if(!["moderator","member"].includes(role))return res.status(400).json({error:"Role must be moderator or member."});
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const party=await client.query("SELECT owner_id FROM parties WHERE id=$1 FOR UPDATE",[req.params.id]);
    if(!party.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Party not found."});}
    if(party.rows[0].owner_id!==req.player.sub){await client.query("ROLLBACK");return res.status(403).json({error:"Only the party owner can change roles."});}
    if(req.params.playerId===req.player.sub){await client.query("ROLLBACK");return res.status(400).json({error:"The owner role cannot be changed here."});}
    const target=await client.query("UPDATE party_members SET role=$1 WHERE party_id=$2 AND player_id=$3 RETURNING player_id",[role,req.params.id,req.params.playerId]);
    if(!target.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Party member not found."});}
    await client.query("UPDATE parties SET updated_at=now() WHERE id=$1",[req.params.id]);
    await client.query("COMMIT");
    res.json({ok:true,playerId:req.params.playerId,role});
  }catch(err){await client.query("ROLLBACK");throw err;}finally{client.release();}
}));
app.delete("/v1/parties/:id/members/:playerId",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const party=await client.query("SELECT owner_id FROM parties WHERE id=$1 FOR UPDATE",[req.params.id]);
    if(!party.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Party not found."});}
    const actor=await client.query("SELECT role FROM party_members WHERE party_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
    const target=await client.query("SELECT role FROM party_members WHERE party_id=$1 AND player_id=$2",[req.params.id,req.params.playerId]);
    if(!actor.rowCount||!target.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Party member not found."});}
    const isOwner=party.rows[0].owner_id===req.player.sub;
    const isModerator=actor.rows[0].role==="moderator";
    if(!isOwner&&!(isModerator&&target.rows[0].role==="member")){await client.query("ROLLBACK");return res.status(403).json({error:"Only the owner can remove moderators; moderators can remove members."});}
    if(req.params.playerId===party.rows[0].owner_id){await client.query("ROLLBACK");return res.status(400).json({error:"The party owner cannot be removed."});}
    await client.query("DELETE FROM party_members WHERE party_id=$1 AND player_id=$2",[req.params.id,req.params.playerId]);
    await client.query("UPDATE parties SET updated_at=now() WHERE id=$1",[req.params.id]);
    await client.query("COMMIT");
    res.json({ok:true});
  }catch(err){await client.query("ROLLBACK");throw err;}finally{client.release();}
}));
app.post("/v1/parties/:id/leave",auth,asyncRoute(async(req,res)=>{
  const member=await requirePartyMember(req.params.id,req.player.sub);
  if(!member)return res.status(404).json({error:"Party membership not found."});
  if(member.role==="owner"){
    const successor=await pool.query("SELECT player_id FROM party_members WHERE party_id=$1 AND player_id<>$2 ORDER BY joined_at LIMIT 1",[req.params.id,req.player.sub]);
    if(successor.rowCount){await pool.query("UPDATE party_members SET role='owner' WHERE party_id=$1 AND player_id=$2",[req.params.id,successor.rows[0].player_id]);await pool.query("UPDATE parties SET owner_id=$2,updated_at=now() WHERE id=$1",[req.params.id,successor.rows[0].player_id]);}
    else await pool.query("DELETE FROM parties WHERE id=$1",[req.params.id]);
  }
  await pool.query("DELETE FROM party_members WHERE party_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  res.json({ok:true});
}));
app.get("/v1/parties/:id/messages",auth,asyncRoute(async(req,res)=>{
  if(!await requirePartyMember(req.params.id,req.player.sub))return res.status(403).json({error:"Join the party to view chat."});
  const result=await pool.query(`SELECT m.id,m.player_id,p.display_name AS name,m.body,m.created_at
    FROM party_messages m JOIN players p ON p.id=m.player_id
    WHERE m.party_id=$1 ORDER BY m.created_at DESC LIMIT 50`,[req.params.id]);
  res.json({messages:result.rows.reverse()});
}));
app.post("/v1/parties/:id/messages",auth,asyncRoute(async(req,res)=>{
  if(!await requirePartyMember(req.params.id,req.player.sub))return res.status(403).json({error:"Join the party to send messages."});
  const body=String(req.body?.body||"").trim().slice(0,500);
  if(!body)return res.status(400).json({error:"Message cannot be empty."});
  const result=await pool.query("INSERT INTO party_messages(party_id,player_id,body) VALUES($1,$2,$3) RETURNING id,created_at",[req.params.id,req.player.sub,body]);
  const sender=await pool.query("SELECT display_name FROM players WHERE id=$1",[req.player.sub]);
  const message={id:result.rows[0].id,partyId:req.params.id,playerId:req.player.sub,name:sender.rows[0]?.display_name||"Player",body,createdAt:result.rows[0].created_at};
  broadcastParty(req.params.id,"party.message",message);
  res.status(201).json({message});
}));
app.get("/v1/notifications",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT id,type,title,body,reference_id,read_at,created_at FROM notifications WHERE player_id=$1 ORDER BY created_at DESC LIMIT 50",[req.player.sub]);
  res.json({notifications:result.rows});
}));
app.patch("/v1/notifications/:id/read",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE notifications SET read_at=COALESCE(read_at,now()) WHERE id=$1 AND player_id=$2 RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(404).json({error:"Notification not found."});
  res.json({ok:true});
}));



app.post("/v1/races",auth,asyncRoute(async(req,res)=>{
  const player=await playerFrom(req); if(!player) return res.status(401).json({error:"Player not found"});
  const id=randomUUID();
  await pool.query("INSERT INTO races(id,status,host_id,max_players) VALUES($1,'waiting',$2,LEAST(8,GREATEST(2,$3)))",[id,player.id,Number(req.body?.maxPlayers)||8]);
  await pool.query("INSERT INTO race_players(race_id,player_id) VALUES($1,$2)",[id,player.id]);
  const race=await raceSnapshot(id); res.status(201).json({race});
}));
app.get("/v1/races/open",auth,asyncRoute(async(_req,res)=>{
  const result=await pool.query(`SELECT r.id,r.level_name,r.level_id,r.max_players,count(rp.player_id)::int AS players
    FROM races r JOIN race_players rp ON rp.race_id=r.id
    WHERE r.status='waiting' AND r.started_at IS NULL GROUP BY r.id ORDER BY r.created_at DESC LIMIT 30`);
  res.json({races:result.rows});
}));
app.post("/v1/races/quick-match",auth,asyncRoute(async(req,res)=>{
  const player=await playerFrom(req); const client=await pool.connect();
  try {
    await client.query("BEGIN");
    let found=await client.query(`SELECT r.id FROM races r
      WHERE r.status='waiting' AND r.started_at IS NULL AND ($1::bigint IS NULL OR r.level_id=$1)
      AND (SELECT count(*) FROM race_players rp WHERE rp.race_id=r.id)<r.max_players
      AND NOT EXISTS(SELECT 1 FROM race_players mine WHERE mine.race_id=r.id AND mine.player_id=$2)
      ORDER BY CASE WHEN EXISTS (
        SELECT 1 FROM race_players existing
        JOIN friendships f ON (f.player_a=LEAST(existing.player_id,$2::uuid) AND f.player_b=GREATEST(existing.player_id,$2::uuid))
        WHERE existing.race_id=r.id
      ) THEN 0 ELSE 1 END, r.created_at
      LIMIT 1 FOR UPDATE OF r SKIP LOCKED`,[req.body?.levelId ?? null,player.id]);
    let raceId;
    if(found.rowCount){raceId=found.rows[0].id;await client.query("INSERT INTO race_players(race_id,player_id) VALUES($1,$2)",[raceId,player.id]);}
    else {raceId=randomUUID();await client.query("INSERT INTO races(id,status,host_id,level_id,level_name) VALUES($1,'waiting',$2,$3,$4)",[raceId,player.id,req.body?.levelId ?? null,String(req.body?.levelName||"Choose a level").slice(0,100)]);await client.query("INSERT INTO race_players(race_id,player_id) VALUES($1,$2)",[raceId,player.id]);}
    await client.query("COMMIT");
    const race=await raceSnapshot(raceId); broadcast(raceId,"race.updated",race); res.json({race});
  } catch(e){await client.query("ROLLBACK");throw e;} finally{client.release();}
}));
app.post("/v1/races/:id/join",auth,asyncRoute(async(req,res)=>{
  const player=await playerFrom(req);
  const check=await pool.query("SELECT status,started_at,max_players,(SELECT count(*) FROM race_players WHERE race_id=races.id)::int AS count FROM races WHERE id=$1",[req.params.id]);
  if(!check.rowCount||check.rows[0].status!=="waiting"||check.rows[0].started_at)return res.status(409).json({error:"Race is not accepting players"});
  if(check.rows[0].count>=check.rows[0].max_players)return res.status(409).json({error:"Race is full"});
  await pool.query("INSERT INTO race_players(race_id,player_id) VALUES($1,$2) ON CONFLICT DO NOTHING",[req.params.id,player.id]);
  const race=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.updated",race);res.json({race});
}));
app.patch("/v1/races/:id/level",auth,asyncRoute(async(req,res)=>{
  const levelId=Number(req.body?.levelId);const levelName=String(req.body?.levelName||"").slice(0,100);
  const result=await pool.query("UPDATE races SET level_id=$1,level_name=$2 WHERE id=$3 AND host_id=$4 AND status='waiting' AND started_at IS NULL RETURNING id",[Number.isSafeInteger(levelId)&&levelId>0?levelId:null,levelName,req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(403).json({error:"Only the host can choose a level while the lobby is waiting"});
  const race=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.updated",race);res.json({race});
}));
app.post("/v1/races/:id/start",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE races SET started_at=now()+interval '10 seconds' WHERE id=$1 AND host_id=$2 AND status='waiting' AND started_at IS NULL AND level_id IS NOT NULL AND (SELECT count(*) FROM race_players WHERE race_id=$1)>=2 RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(409).json({error:"Need a selected level and at least two players; only the host can start, and a countdown may already be running."});
  const race=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.countdown",race);res.json({race});
}));
app.post("/v1/races/:id/progress",auth,asyncRoute(async(req,res)=>{
  const progress=Math.max(0,Math.min(100,Math.floor(Number(req.body?.progress)||0)));
  const attempt=Boolean(req.body?.newAttempt);
  const update=await pool.query(`UPDATE race_players rp SET progress=$1,best_progress=GREATEST(best_progress,$1),
    attempts=attempts+CASE WHEN $2 THEN 1 ELSE 0 END
    FROM races r WHERE rp.race_id=$3 AND rp.player_id=$4 AND r.id=rp.race_id AND r.status='racing'
    RETURNING rp.player_id`,[progress,attempt,req.params.id,req.player.sub]);
  if(!update.rowCount)return res.status(409).json({error:"You are not in an active race"});
  const race=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.progress",race);res.json({race});
}));
app.post("/v1/races/:id/finish",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const race=await client.query("SELECT status FROM races WHERE id=$1 FOR UPDATE",[req.params.id]);
    if(!race.rowCount||race.rows[0].status!=="racing"){await client.query("ROLLBACK");return res.status(409).json({error:"Race is not active"});}
    const player=await client.query("UPDATE race_players SET progress=100,best_progress=100,finished_at=now() WHERE race_id=$1 AND player_id=$2 AND finished_at IS NULL RETURNING player_id",[req.params.id,req.player.sub]);
    if(!player.rowCount){await client.query("ROLLBACK");return res.status(409).json({error:"Already finished or not in this race"});}
    const winner=await client.query("SELECT winner_id FROM races WHERE id=$1",[req.params.id]);
    const place=await client.query("SELECT count(*)::int+1 AS place FROM race_players WHERE race_id=$1 AND finished_at IS NOT NULL AND player_id<>$2",[req.params.id,req.player.sub]);
    await client.query("UPDATE race_players SET finish_place=$3 WHERE race_id=$1 AND player_id=$2",[req.params.id,req.player.sub,place.rows[0].place]);
    if(!winner.rows[0].winner_id){
      await client.query("UPDATE races SET winner_id=$2 WHERE id=$1",[req.params.id,req.player.sub]);
      await client.query(`INSERT INTO notifications(player_id,type,title,body,reference_id)
        SELECT player_id,'race_winner','Race winner decided','Another racer finished first in your GD+ race.',$1
        FROM race_players WHERE race_id=$1 AND player_id<>$2`,[req.params.id,req.player.sub]);
    }
    const remaining=await client.query("SELECT count(*)::int AS n FROM race_players WHERE race_id=$1 AND finished_at IS NULL",[req.params.id]);
    if(remaining.rows[0].n===0)await client.query("UPDATE races SET status='finished',finished_at=now() WHERE id=$1",[req.params.id]);
    await client.query("COMMIT");
    const snapshot=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.finished",snapshot);res.json({race:snapshot});
  }catch(e){await client.query("ROLLBACK");throw e;}finally{client.release();}
}));

app.get("/v1/races/history",auth,asyncRoute(async(req,res)=>{
  const stats=await pool.query("SELECT count(*)::int AS races,count(*) FILTER(WHERE rp.finish_place=1)::int AS wins,count(*) FILTER(WHERE rp.finish_place IS NOT NULL)::int AS finishes,COALESCE(round(avg(rp.attempts)::numeric,1),0) AS avg_attempts,COALESCE(max(rp.best_progress),0)::int AS best_progress FROM race_players rp JOIN races r ON r.id=rp.race_id WHERE rp.player_id=$1 AND r.status='finished'",[req.player.sub]);
  const history=await pool.query("SELECT r.id,r.level_name,r.level_id,r.finished_at,winner.display_name AS winner_name,rp.finish_place,rp.attempts,rp.best_progress,(SELECT count(*)::int FROM race_players allp WHERE allp.race_id=r.id) AS player_count FROM race_players rp JOIN races r ON r.id=rp.race_id LEFT JOIN players winner ON winner.id=r.winner_id WHERE rp.player_id=$1 AND r.status='finished' ORDER BY r.finished_at DESC LIMIT 25",[req.player.sub]);
  const row=stats.rows[0];
  res.json({stats:{races:row.races,wins:row.wins,finishes:row.finishes,avgAttempts:Number(row.avg_attempts),bestProgress:row.best_progress},history:history.rows});
}));
app.get("/v1/races/:id",auth,asyncRoute(async(req,res)=>{
  const started=await pool.query("UPDATE races SET status='racing' WHERE id=$1 AND status='waiting' AND started_at IS NOT NULL AND started_at<=now() RETURNING id",[req.params.id]);
  if(started.rowCount){const live=await raceSnapshot(req.params.id);broadcast(req.params.id,"race.started",live);}
  const race=await raceSnapshot(req.params.id);if(!race)return res.status(404).json({error:"Race not found"});
  if(!race.players.some(p=>p.id===req.player.sub))return res.status(403).json({error:"Join this race to view it"});
  res.json({race});
}));


function safeMediaUrl(value) {
  try { const u=new URL(String(value||"")); return u.protocol==="https:" && u.hostname.length>0 ? u.toString() : null; }
  catch { return null; }
}
app.post("/v1/races/:id/invites",auth,asyncRoute(async(req,res)=>{
  const target=String(req.body?.playerId||"");
  if(!/^[0-9a-f-]{36}$/i.test(target)||target===req.player.sub)return res.status(400).json({error:"Enter a valid friend ID."});
  const member=await pool.query("SELECT 1 FROM race_players WHERE race_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"Join the race before inviting friends."});
  const race=await pool.query("SELECT status,started_at FROM races WHERE id=$1",[req.params.id]);
  if(!race.rowCount||race.rows[0].status!=="waiting"||race.rows[0].started_at)return res.status(409).json({error:"Race is no longer accepting invites."});
  const friend=await pool.query("SELECT 1 FROM friendships WHERE player_a=LEAST($1::uuid,$2::uuid) AND player_b=GREATEST($1::uuid,$2::uuid)",[req.player.sub,target]);
  if(!friend.rowCount)return res.status(403).json({error:"You can only invite friends."});
  const invite=await pool.query("INSERT INTO race_invites(race_id,sender_id,receiver_id) VALUES($1,$2,$3) ON CONFLICT DO NOTHING RETURNING id",[req.params.id,req.player.sub,target]);
  if(!invite.rowCount)return res.status(409).json({error:"Invite already pending."});
  await pool.query("INSERT INTO notifications(player_id,type,title,body,reference_id) VALUES($1,'race_invite','Race invitation','A friend invited you to a GD+ race.',$2)",[target,invite.rows[0].id]);
  res.status(201).json({inviteId:invite.rows[0].id});
}));
app.get("/v1/race-invites",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT i.id,i.race_id,i.created_at,p.display_name AS sender_name,r.level_name,r.status AS race_status,(SELECT count(*)::int FROM race_players rp WHERE rp.race_id=r.id) AS players FROM race_invites i JOIN players p ON p.id=i.sender_id JOIN races r ON r.id=i.race_id WHERE i.receiver_id=$1 AND i.status='pending' AND r.status='waiting' AND r.started_at IS NULL ORDER BY i.created_at DESC",[req.player.sub]);
  res.json({invites:result.rows});
}));
app.post("/v1/race-invites/:id/accept",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try {
    await client.query("BEGIN");
    const invite=await client.query("SELECT race_id FROM race_invites WHERE id=$1 AND receiver_id=$2 AND status='pending' FOR UPDATE",[req.params.id,req.player.sub]);
    if(!invite.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Race invite not found."});}
    const race=await client.query("SELECT status,started_at,max_players,(SELECT count(*) FROM race_players WHERE race_id=races.id)::int AS count FROM races WHERE id=$1 FOR UPDATE",[invite.rows[0].race_id]);
    if(!race.rowCount||race.rows[0].status!=="waiting"||race.rows[0].started_at||race.rows[0].count>=race.rows[0].max_players){await client.query("ROLLBACK");return res.status(409).json({error:"Race is no longer available."});}
    await client.query("INSERT INTO race_players(race_id,player_id) VALUES($1,$2) ON CONFLICT DO NOTHING",[invite.rows[0].race_id,req.player.sub]);
    await client.query("UPDATE race_invites SET status='accepted',updated_at=now() WHERE id=$1",[req.params.id]);
    await client.query("COMMIT");
    const raceState=await raceSnapshot(invite.rows[0].race_id);broadcast(invite.rows[0].race_id,"race.updated",raceState);
    res.json({ok:true,race:raceState});
  } catch(e){await client.query("ROLLBACK");throw e;} finally{client.release();}
}));
app.post("/v1/race-invites/:id/decline",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE race_invites SET status='declined',updated_at=now() WHERE id=$1 AND receiver_id=$2 AND status='pending' RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(404).json({error:"Race invite not found."});
  res.json({ok:true});
}));

app.post("/v1/creators/:playerId/follow",auth,asyncRoute(async(req,res)=>{
  if(req.params.playerId===req.player.sub)return res.status(400).json({error:"You cannot follow yourself."});
  const exists=await pool.query("SELECT 1 FROM players WHERE id=$1",[req.params.playerId]);
  if(!exists.rowCount)return res.status(404).json({error:"Creator not found."});
  await pool.query("INSERT INTO creator_follows(follower_id,creator_id) VALUES($1,$2) ON CONFLICT DO NOTHING",[req.player.sub,req.params.playerId]);
  res.json({ok:true});
}));
app.delete("/v1/creators/:playerId/follow",auth,asyncRoute(async(req,res)=>{
  await pool.query("DELETE FROM creator_follows WHERE follower_id=$1 AND creator_id=$2",[req.player.sub,req.params.playerId]);
  res.json({ok:true});
}));
app.get("/v1/creators/:playerId",auth,asyncRoute(async(req,res)=>{
  const profile=await pool.query("SELECT p.id,p.display_name,(SELECT count(*)::int FROM creator_follows WHERE creator_id=p.id) AS followers,(SELECT count(*)::int FROM creator_posts WHERE player_id=p.id AND removed_at IS NULL) AS posts FROM players p WHERE p.id=$1",[req.params.playerId]);
  if(!profile.rowCount)return res.status(404).json({error:"Creator not found."});
  res.json({creator:profile.rows[0]});
}));
app.post("/v1/watch/upload-url",auth,asyncRoute(async(req,res)=>{
  if(!mediaReady)return res.status(503).json({error:"Video storage is not configured."});
  const type=String(req.body?.contentType||"");
  const bytes=Number(req.body?.size);
  const extensions={"video/mp4":"mp4","video/webm":"webm","video/quicktime":"mov"};
  if(!extensions[type]||!Number.isSafeInteger(bytes)||bytes<1||bytes>100*1024*1024)return res.status(400).json({error:"Use MP4, WebM, or MOV video up to 100 MB."});
  const key=req.player.sub+"/"+randomUUID()+"."+extensions[type];
  const command=new PutObjectCommand({Bucket:MEDIA_BUCKET,Key:key,ContentType:type,ContentLength:bytes});
  const uploadUrl=await getSignedUrl(s3,command,{expiresIn:600});
  res.json({uploadUrl,objectKey:key,method:"PUT",headers:{"Content-Type":type,"Content-Length":String(bytes)},expiresIn:600});
}));
app.post("/v1/watch/posts",auth,asyncRoute(async(req,res)=>{
  const title=String(req.body?.title||"").trim().slice(0,100);
  const description=String(req.body?.description||"").trim().slice(0,1000);
  const mediaUrl=safeMediaUrl(req.body?.mediaUrl);
  const objectKey=String(req.body?.objectKey||"");
  const storedMedia=objectKey.startsWith(req.player.sub+"/") && /^[a-f0-9-]{36}\/(?:[a-f0-9-]{36})\.(?:mp4|webm|mov)$/i.test(objectKey) ? "neon://"+objectKey : mediaUrl;
  const mediaType=req.body?.mediaType==="clip"?"clip":"video";
  const visibility=req.body?.visibility==="unlisted"?"unlisted":"public";
  if(title.length<2||!storedMedia)return res.status(400).json({error:"A title and a valid HTTPS URL or completed GD+ upload are required."});
  const count=await pool.query("SELECT count(*)::int AS n FROM creator_posts WHERE player_id=$1 AND created_at>now()-interval '24 hours'",[req.player.sub]);
  if(count.rows[0].n>=10)return res.status(429).json({error:"Daily post limit reached."});
  const result=await pool.query("INSERT INTO creator_posts(player_id,title,description,media_url,media_type,visibility) VALUES($1,$2,$3,$4,$5,$6) RETURNING id,created_at",[req.player.sub,title,description,storedMedia,mediaType,visibility]);
  await pool.query("INSERT INTO notifications(player_id,type,title,body,reference_id) SELECT follower_id,'creator_upload','New creator upload',$2,$3 FROM creator_follows WHERE creator_id=$1",[req.player.sub,title,result.rows[0].id]);
  res.status(201).json({post:{id:result.rows[0].id,title,description,mediaUrl:storedMedia.startsWith("neon://")?"uploaded":storedMedia,mediaType,createdAt:result.rows[0].created_at}});
}));
app.get("/v1/watch/feed",auth,asyncRoute(async(req,res)=>{
  const cursor=String(req.query.cursor||"");
  const query=String(req.query.q||"").trim().slice(0,80);
  const sort=["latest","trending","following"].includes(req.query.sort)?req.query.sort:"latest";
  const result=await pool.query("SELECT cp.id,cp.title,cp.description,cp.media_url,cp.media_type,cp.created_at,p.id AS creator_id,p.display_name AS creator_name,(SELECT count(*)::int FROM creator_post_likes l WHERE l.post_id=cp.id) AS likes,(SELECT count(*)::int FROM creator_comments c WHERE c.post_id=cp.id) AS comments,EXISTS(SELECT 1 FROM creator_post_likes l WHERE l.post_id=cp.id AND l.player_id=$1) AS liked,EXISTS(SELECT 1 FROM creator_saves s WHERE s.post_id=cp.id AND s.player_id=$1) AS saved FROM creator_posts cp JOIN players p ON p.id=cp.player_id WHERE cp.removed_at IS NULL AND cp.visibility='public' AND ($2='' OR cp.created_at<$2::timestamptz) AND ($3='' OR cp.title ILIKE $3 OR p.display_name ILIKE $3) AND ($4<>'following' OR EXISTS(SELECT 1 FROM creator_follows f WHERE f.follower_id=$1 AND f.creator_id=p.id)) ORDER BY CASE WHEN $4='trending' THEN (SELECT count(*) FROM creator_post_likes l WHERE l.post_id=cp.id) END DESC NULLS LAST,cp.created_at DESC LIMIT 30",[req.player.sub,cursor,query?"%"+query+"%":"",sort]);
  const posts=await Promise.all(result.rows.map(async post=>({...post,media_url:post.media_url.startsWith("neon://")&&mediaReady?await getSignedUrl(s3,new GetObjectCommand({Bucket:MEDIA_BUCKET,Key:post.media_url.slice(7)}),{expiresIn:3600}):post.media_url})));
  res.json({posts,nextCursor:posts.length?posts[posts.length-1].created_at:null,sort});
}));
app.post("/v1/watch/posts/:id/like",auth,asyncRoute(async(req,res)=>{
  const post=await pool.query("SELECT player_id FROM creator_posts WHERE id=$1 AND removed_at IS NULL",[req.params.id]);
  if(!post.rowCount)return res.status(404).json({error:"Post not found."});
  await pool.query("INSERT INTO creator_post_likes(post_id,player_id) VALUES($1,$2) ON CONFLICT DO NOTHING",[req.params.id,req.player.sub]);
  res.json({ok:true});
}));
app.delete("/v1/watch/posts/:id/like",auth,asyncRoute(async(req,res)=>{
  await pool.query("DELETE FROM creator_post_likes WHERE post_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  res.json({ok:true});
}));
app.get("/v1/watch/posts/:id/comments",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT c.id,c.body,c.created_at,p.id AS player_id,p.display_name AS name FROM creator_comments c JOIN players p ON p.id=c.player_id WHERE c.post_id=$1 ORDER BY c.created_at DESC LIMIT 50",[req.params.id]);
  res.json({comments:result.rows.reverse()});
}));
app.post("/v1/watch/posts/:id/comments",auth,asyncRoute(async(req,res)=>{
  const body=String(req.body?.body||"").trim().slice(0,500);
  if(!body)return res.status(400).json({error:"Comment cannot be empty."});
  const post=await pool.query("SELECT player_id FROM creator_posts WHERE id=$1 AND removed_at IS NULL",[req.params.id]);
  if(!post.rowCount)return res.status(404).json({error:"Post not found."});
  const result=await pool.query("INSERT INTO creator_comments(post_id,player_id,body) VALUES($1,$2,$3) RETURNING id,created_at",[req.params.id,req.player.sub,body]);
  res.status(201).json({comment:{id:result.rows[0].id,body,createdAt:result.rows[0].created_at}});
}));
app.post("/v1/watch/posts/:id/save",auth,asyncRoute(async(req,res)=>{
  await pool.query("INSERT INTO creator_saves(player_id,post_id) SELECT $1,id FROM creator_posts WHERE id=$2 AND removed_at IS NULL ON CONFLICT DO NOTHING",[req.player.sub,req.params.id]);
  res.json({ok:true});
}));
app.get("/v1/watch/saved",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT cp.id,cp.title,cp.description,cp.media_url,cp.media_type,cp.created_at,p.display_name AS creator_name FROM creator_saves s JOIN creator_posts cp ON cp.id=s.post_id JOIN players p ON p.id=cp.player_id WHERE s.player_id=$1 AND cp.removed_at IS NULL ORDER BY s.created_at DESC LIMIT 50",[req.player.sub]);
  const posts=await Promise.all(result.rows.map(async post=>({...post,media_url:post.media_url.startsWith("neon://")&&mediaReady?await getSignedUrl(s3,new GetObjectCommand({Bucket:MEDIA_BUCKET,Key:post.media_url.slice(7)}),{expiresIn:3600}):post.media_url})));
  res.json({posts});
}));
app.post("/v1/watch/posts/:id/report",auth,asyncRoute(async(req,res)=>{
  const reason=String(req.body?.reason||"").trim().slice(0,300);
  if(reason.length<3)return res.status(400).json({error:"Please include a report reason."});
  const result=await pool.query("INSERT INTO creator_reports(reporter_id,post_id,reason) VALUES($1,$2,$3) ON CONFLICT DO NOTHING RETURNING id",[req.player.sub,req.params.id,reason]);
  if(!result.rowCount)return res.status(409).json({error:"You already reported this post."});
  await pool.query("UPDATE creator_posts SET removed_at=now() WHERE id=$1 AND (SELECT count(*) FROM creator_reports WHERE post_id=$1)>=3",[req.params.id]);
  res.status(201).json({ok:true});
}));


app.post("/v1/watch/playlists",auth,asyncRoute(async(req,res)=>{
  const title=String(req.body?.title||"").trim().slice(0,80);
  const description=String(req.body?.description||"").trim().slice(0,500);
  const visibility=req.body?.visibility==="unlisted"?"unlisted":"public";
  if(title.length<2)return res.status(400).json({error:"Playlist title must be at least 2 characters."});
  const result=await pool.query("INSERT INTO creator_playlists(owner_id,title,description,visibility) VALUES($1,$2,$3,$4) RETURNING id,created_at",[req.player.sub,title,description,visibility]);
  res.status(201).json({playlist:{id:result.rows[0].id,title,description,visibility,createdAt:result.rows[0].created_at}});
}));
app.get("/v1/watch/playlists/me",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT pl.id,pl.title,pl.description,pl.visibility,pl.created_at,count(pp.post_id)::int AS video_count FROM creator_playlists pl LEFT JOIN creator_playlist_posts pp ON pp.playlist_id=pl.id WHERE pl.owner_id=$1 GROUP BY pl.id ORDER BY pl.created_at DESC",[req.player.sub]);
  res.json({playlists:result.rows});
}));
app.post("/v1/watch/playlists/:id/posts",auth,asyncRoute(async(req,res)=>{
  const postId=String(req.body?.postId||"");
  const playlist=await pool.query("SELECT id FROM creator_playlists WHERE id=$1 AND owner_id=$2",[req.params.id,req.player.sub]);
  if(!playlist.rowCount)return res.status(404).json({error:"Playlist not found."});
  const post=await pool.query("SELECT id FROM creator_posts WHERE id=$1 AND removed_at IS NULL",[postId]);
  if(!post.rowCount)return res.status(404).json({error:"Video not found."});
  const count=await pool.query("SELECT count(*)::int AS n FROM creator_playlist_posts WHERE playlist_id=$1",[req.params.id]);
  if(count.rows[0].n>=100)return res.status(409).json({error:"Playlist is full (100 videos)."});
  await pool.query("INSERT INTO creator_playlist_posts(playlist_id,post_id,position) VALUES($1,$2,$3) ON CONFLICT DO NOTHING",[req.params.id,postId,count.rows[0].n]);
  res.status(201).json({ok:true});
}));
app.get("/v1/watch/playlists/:id",auth,asyncRoute(async(req,res)=>{
  const playlist=await pool.query("SELECT pl.id,pl.owner_id,pl.title,pl.description,pl.visibility,p.display_name AS creator_name FROM creator_playlists pl JOIN players p ON p.id=pl.owner_id WHERE pl.id=$1",[req.params.id]);
  if(!playlist.rowCount)return res.status(404).json({error:"Playlist not found."});
  if(playlist.rows[0].visibility==="unlisted"&&playlist.rows[0].owner_id!==req.player.sub)return res.status(403).json({error:"This playlist is unlisted."});
  const videos=await pool.query("SELECT cp.id,cp.title,cp.description,cp.media_url,cp.media_type,cp.created_at,p.display_name AS creator_name FROM creator_playlist_posts pp JOIN creator_posts cp ON cp.id=pp.post_id JOIN players p ON p.id=cp.player_id WHERE pp.playlist_id=$1 AND cp.removed_at IS NULL ORDER BY pp.position,pp.added_at",[req.params.id]);
  const items=await Promise.all(videos.rows.map(async item=>({...item,media_url:item.media_url.startsWith("neon://")&&mediaReady?await getSignedUrl(s3,new GetObjectCommand({Bucket:MEDIA_BUCKET,Key:item.media_url.slice(7)}),{expiresIn:3600}):item.media_url})));
  res.json({playlist:playlist.rows[0],videos:items});
}));
app.delete("/v1/watch/playlists/:id/posts/:postId",auth,asyncRoute(async(req,res)=>{
  const owner=await pool.query("SELECT 1 FROM creator_playlists WHERE id=$1 AND owner_id=$2",[req.params.id,req.player.sub]);
  if(!owner.rowCount)return res.status(404).json({error:"Playlist not found."});
  await pool.query("DELETE FROM creator_playlist_posts WHERE playlist_id=$1 AND post_id=$2",[req.params.id,req.params.postId]);
  res.json({ok:true});
}));

app.post("/v1/editor/sessions",auth,asyncRoute(async(req,res)=>{
  const name=String(req.body?.name||"Untitled collaboration").trim().slice(0,100);
  const levelId=Number(req.body?.levelId);
  const id=randomUUID();
  await pool.query("INSERT INTO editor_sessions(id,owner_id,name,level_id) VALUES($1,$2,$3,$4)",[id,req.player.sub,name,Number.isSafeInteger(levelId)&&levelId>0?levelId:null]);
  await pool.query("INSERT INTO editor_session_members(session_id,player_id,role) VALUES($1,$2,'owner')",[id,req.player.sub]);
  res.status(201).json({session:{id,name,ownerId:req.player.sub,revision:0}});
}));
app.get("/v1/editor/sessions",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("SELECT s.id,s.name,s.level_id,s.status,s.revision,m.role FROM editor_session_members m JOIN editor_sessions s ON s.id=m.session_id WHERE m.player_id=$1 AND s.status='open' ORDER BY s.updated_at DESC",[req.player.sub]);
  res.json({sessions:result.rows});
}));
app.post("/v1/editor/sessions/:id/invites",auth,asyncRoute(async(req,res)=>{
  const target=String(req.body?.playerId||"");
  if(!/^[0-9a-f-]{36}$/i.test(target))return res.status(400).json({error:"Enter a valid friend ID."});
  const owner=await pool.query("SELECT owner_id FROM editor_sessions WHERE id=$1 AND status='open'",[req.params.id]);
  if(!owner.rowCount||owner.rows[0].owner_id!==req.player.sub)return res.status(403).json({error:"Only the session owner can invite editors."});
  const friend=await pool.query("SELECT 1 FROM friendships WHERE player_a=LEAST($1::uuid,$2::uuid) AND player_b=GREATEST($1::uuid,$2::uuid)",[req.player.sub,target]);
  if(!friend.rowCount)return res.status(403).json({error:"You can only invite friends."});
  await pool.query("INSERT INTO editor_session_members(session_id,player_id,role) VALUES($1,$2,'editor') ON CONFLICT(session_id,player_id) DO UPDATE SET role='editor'",[req.params.id,target]);
  await pool.query("INSERT INTO notifications(player_id,type,title,body,reference_id) VALUES($1,'editor_invite','Editor collaboration invite','A friend invited you to collaborate.',$2)",[target,req.params.id]);
  res.status(201).json({ok:true});
}));
app.get("/v1/editor/sessions/:id",auth,asyncRoute(async(req,res)=>{
  const member=await pool.query("SELECT role FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const session=await pool.query("SELECT id,name,level_id,status,revision FROM editor_sessions WHERE id=$1",[req.params.id]);
  const members=await pool.query("SELECT p.id,p.display_name AS name,m.role,(p.last_seen_at>now()-interval '90 seconds') AS online FROM editor_session_members m JOIN players p ON p.id=m.player_id WHERE m.session_id=$1 ORDER BY m.joined_at",[req.params.id]);
  res.json({session:session.rows[0],members:members.rows,role:member.rows[0].role});
}));
app.get("/v1/editor/sessions/:id/snapshot",auth,asyncRoute(async(req,res)=>{
  const member=await pool.query("SELECT 1 FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const result=await pool.query("SELECT revision,player_id,operation,created_at FROM editor_operations WHERE session_id=$1 AND operation->>'type'='snapshot' ORDER BY revision DESC LIMIT 1",[req.params.id]);
  res.json({snapshot:result.rows[0]||null});
}));
app.get("/v1/editor/sessions/:id/operations",auth,asyncRoute(async(req,res)=>{
  const member=await pool.query("SELECT 1 FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const after=Math.max(0,Number(req.query.after)||0);
  const result=await pool.query("SELECT revision,player_id,operation,created_at FROM editor_operations WHERE session_id=$1 AND revision>$2 ORDER BY revision LIMIT 200",[req.params.id,after]);
  res.json({operations:result.rows});
}));
app.post("/v1/editor/sessions/:id/operations",auth,asyncRoute(async(req,res)=>{
  const operation=req.body?.operation;
  const baseRevision=Number(req.body?.baseRevision);
  if(!operation||typeof operation!=="object"||Array.isArray(operation)||JSON.stringify(operation).length>1800000||!Number.isSafeInteger(baseRevision)||baseRevision<0)return res.status(400).json({error:"Provide a valid operation and baseRevision."});
  const client=await pool.connect();
  try {
    await client.query("BEGIN");
    const session=await client.query("SELECT revision,status FROM editor_sessions WHERE id=$1 FOR UPDATE",[req.params.id]);
    if(!session.rowCount||session.rows[0].status!=="open"){await client.query("ROLLBACK");return res.status(404).json({error:"Collaboration is closed."});}
    const member=await client.query("SELECT role FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
    if(!member.rowCount||!["owner","editor"].includes(member.rows[0].role)){await client.query("ROLLBACK");return res.status(403).json({error:"You do not have edit permission."});}
    if(Number(session.rows[0].revision)!==baseRevision){await client.query("ROLLBACK");return res.status(409).json({error:"Revision conflict. Fetch operations and retry.",currentRevision:Number(session.rows[0].revision)});}
    const revision=baseRevision+1;
    await client.query("INSERT INTO editor_operations(session_id,revision,player_id,operation) VALUES($1,$2,$3,$4)",[req.params.id,revision,req.player.sub,JSON.stringify(operation)]);
    await client.query("UPDATE editor_sessions SET revision=$2,updated_at=now() WHERE id=$1",[req.params.id,revision]);
    await client.query("COMMIT");
    const published = {revision, playerId:req.player.sub, operation};
    broadcastEditor(req.params.id, "editor.operation", published);
    res.status(201).json({revision});
  } catch(e){await client.query("ROLLBACK");throw e;} finally{client.release();}
}));
app.post("/v1/editor/sessions/:id/close",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE editor_sessions SET status='closed',updated_at=now() WHERE id=$1 AND owner_id=$2 AND status='open' RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(403).json({error:"Only the owner can close this session."});
  res.json({ok:true});
}));


app.get("/v1/editor/sessions/:id/history",auth,asyncRoute(async(req,res)=>{
  const member=await pool.query("SELECT 1 FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const before=Math.max(0,Number(req.query.before)||Number.MAX_SAFE_INTEGER);
  const result=await pool.query("SELECT o.revision,o.player_id,p.display_name AS author,o.operation,o.created_at FROM editor_operations o JOIN players p ON p.id=o.player_id WHERE o.session_id=$1 AND o.revision<$2 ORDER BY o.revision DESC LIMIT 50",[req.params.id,before]);
  res.json({history:result.rows});
}));
app.post("/v1/editor/sessions/:id/restore/:revision",auth,asyncRoute(async(req,res)=>{
  const client=await pool.connect();
  try{
    await client.query("BEGIN");
    const session=await client.query("SELECT revision,status FROM editor_sessions WHERE id=$1 FOR UPDATE",[req.params.id]);
    const member=await client.query("SELECT role FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
    if(!session.rowCount||session.rows[0].status!=="open"){await client.query("ROLLBACK");return res.status(404).json({error:"Collaboration is closed."});}
    if(!member.rowCount||!["owner","editor"].includes(member.rows[0].role)){await client.query("ROLLBACK");return res.status(403).json({error:"You cannot restore this collaboration."});}
    const target=await client.query("SELECT operation FROM editor_operations WHERE session_id=$1 AND revision=$2 AND operation->>'type'='snapshot'",[req.params.id,req.params.revision]);
    if(!target.rowCount){await client.query("ROLLBACK");return res.status(404).json({error:"Snapshot revision not found."});}
    const revision=Number(session.rows[0].revision)+1;
    const operation={...target.rows[0].operation,restoredFrom:Number(req.params.revision),type:"snapshot"};
    await client.query("INSERT INTO editor_operations(session_id,revision,player_id,operation) VALUES($1,$2,$3,$4)",[req.params.id,revision,req.player.sub,JSON.stringify(operation)]);
    await client.query("UPDATE editor_sessions SET revision=$2,updated_at=now() WHERE id=$1",[req.params.id,revision]);
    await client.query("COMMIT");
    broadcastEditor(req.params.id,"editor.operation",{revision,playerId:req.player.sub,operation});
    res.status(201).json({revision,restoredFrom:Number(req.params.revision),operation});
  }catch(e){await client.query("ROLLBACK");throw e;}finally{client.release();}
}));
app.get("/v1/editor/sessions/:id/chat",auth,asyncRoute(async(req,res)=>{
  const member=await pool.query("SELECT 1 FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const result=await pool.query("SELECT c.id,c.body,c.created_at,p.id AS player_id,p.display_name AS name FROM editor_session_chat c JOIN players p ON p.id=c.player_id WHERE c.session_id=$1 ORDER BY c.created_at DESC LIMIT 50",[req.params.id]);
  res.json({messages:result.rows.reverse()});
}));
app.post("/v1/editor/sessions/:id/chat",auth,asyncRoute(async(req,res)=>{
  const body=String(req.body?.body||"").trim().slice(0,500);
  if(!body)return res.status(400).json({error:"Message cannot be empty."});
  const member=await pool.query("SELECT 1 FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  if(!member.rowCount)return res.status(403).json({error:"You are not in this collaboration."});
  const result=await pool.query("INSERT INTO editor_session_chat(session_id,player_id,body) VALUES($1,$2,$3) RETURNING id,created_at",[req.params.id,req.player.sub,body]);
  const message={id:result.rows[0].id,playerId:req.player.sub,name:req.player.name,body,createdAt:result.rows[0].created_at};
  broadcastEditor(req.params.id,"editor.chat",message);
  res.status(201).json({message});
}));
app.patch("/v1/editor/sessions/:id/members/:playerId",auth,asyncRoute(async(req,res)=>{
  const role=String(req.body?.role||"");
  if(!["editor","viewer"].includes(role))return res.status(400).json({error:"Role must be editor or viewer."});
  const owner=await pool.query("SELECT 1 FROM editor_sessions WHERE id=$1 AND owner_id=$2 AND status='open'",[req.params.id,req.player.sub]);
  if(!owner.rowCount)return res.status(403).json({error:"Only the owner can change member roles."});
  const changed=await pool.query("UPDATE editor_session_members SET role=$3 WHERE session_id=$1 AND player_id=$2 AND role<>'owner' RETURNING player_id,role",[req.params.id,req.params.playerId,role]);
  if(!changed.rowCount)return res.status(404).json({error:"Member not found."});
  broadcastEditor(req.params.id,"editor.member.role",changed.rows[0]);
  res.json({member:changed.rows[0]});
}));
app.delete("/v1/editor/sessions/:id/members/me",auth,asyncRoute(async(req,res)=>{
  const owner=await pool.query("SELECT owner_id FROM editor_sessions WHERE id=$1 AND status='open'",[req.params.id]);
  if(!owner.rowCount)return res.status(404).json({error:"Collaboration not found."});
  if(owner.rows[0].owner_id===req.player.sub)return res.status(409).json({error:"The owner must close the room instead of leaving."});
  await pool.query("DELETE FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[req.params.id,req.player.sub]);
  broadcastEditor(req.params.id,"editor.member.left",{playerId:req.player.sub});
  res.json({ok:true});
}));

app.post("/v1/live/sessions",auth,asyncRoute(async(req,res)=>{
  const title=String(req.body?.title||"GD+ Live").trim().slice(0,100);
  const playbackUrl=req.body?.playbackUrl?safeMediaUrl(req.body.playbackUrl):null;
  if(req.body?.playbackUrl&&!playbackUrl)return res.status(400).json({error:"Playback URL must use HTTPS."});
  const partyId=req.body?.partyId||null;
  if(partyId&&!await requirePartyMember(partyId,req.player.sub))return res.status(403).json({error:"Join that party first."});
  const id=randomUUID();
  await pool.query("INSERT INTO live_sessions(id,host_id,party_id,title,playback_url) VALUES($1,$2,$3,$4,$5)",[id,req.player.sub,partyId,title,playbackUrl]);
  res.status(201).json({session:{id,title,status:"live",playbackUrl,transportConfigured:false}});
}));

app.get("/live/:id",(_req,res)=>{
  res.type("html").send(`<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>GD+ Live</title><style>
  *{box-sizing:border-box}body{margin:0;background:#101010;color:#fff;font:15px system-ui}main{max-width:1100px;margin:auto;padding:18px}
  header{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-bottom:14px}h1{font-size:22px;margin:0;color:#ffd52a}
  .stage{position:relative;background:#050505;border:1px solid #393939;border-radius:12px;overflow:hidden;aspect-ratio:16/9;display:grid;place-items:center}
  video{width:100%;height:100%;object-fit:contain;background:#000}.empty{color:#aaa;text-align:center;padding:20px}
  .hud{position:absolute;left:12px;top:12px;display:flex;gap:9px;align-items:center;background:#111d;padding:8px 12px;border-radius:9px}
  .cube{width:28px;height:28px;background:#ffd52a;color:#111;display:grid;place-items:center;font-weight:900;border:3px solid #fff;border-radius:5px}
  .stats{position:absolute;right:12px;top:12px;background:#111d;padding:8px 12px;border-radius:9px;font-weight:800}
  .tap{position:absolute;width:26px;height:26px;border:3px solid #ffe04a;border-radius:50%;transform:translate(-50%,-50%);box-shadow:0 0 16px #ffd52a;pointer-events:none;animation:pop .5s ease-out forwards}
  @keyframes pop{from{opacity:1;scale:.6}to{opacity:0;scale:1.8}}
  .bar{display:flex;gap:10px;flex-wrap:wrap;margin-top:12px;color:#bbb}.pill{background:#222;padding:7px 10px;border-radius:8px}
  </style></head><body><main><header><h1>GD+ LIVE</h1><span id="state">Connecting…</span></header>
  <section class="stage" id="stage"><video id="video" controls playsinline autoplay></video><div class="empty" id="empty">Waiting for the host's gameplay video…</div>
  <div class="hud"><div class="cube" id="icon">1</div><div><b id="player">Player</b><div id="device" style="font-size:12px;color:#bbb">Device unknown</div></div></div>
  <div class="stats"><span id="cps">0</span> CPS</div></section>
  <div class="bar"><span class="pill" id="room">Room: ${_req.params.id}</span><span class="pill" id="stream">Video: not connected</span></div></main>
  <script>
  const roomId=${JSON.stringify(_req.params.id)};
  const $=id=>document.getElementById(id);
  let token="",socket=null;
  async function start(){
    try{
      const session=await fetch("/v1/session",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({displayName:"GD+ Spectator"})}).then(r=>r.json());
      token=session.token;
      const rooms=await fetch("/v1/live/sessions",{headers:{Authorization:"Bearer "+token}}).then(r=>r.json());
      const room=(rooms.sessions||[]).find(x=>x.id===roomId);
      if(!room)throw new Error("This live room is no longer active.");
      const joined=await fetch("/v1/live/sessions/"+encodeURIComponent(roomId)+"/join",{method:"POST",headers:{Authorization:"Bearer "+token,"Content-Type":"application/json"},body:"{}"}).then(async r=>{const d=await r.json();if(!r.ok)throw new Error(d.error||"Could not join");return d});
      if(joined.playbackUrl){$("video").src=joined.playbackUrl;$("empty").hidden=true;$("stream").textContent="Video source connected";$("video").play().catch(()=>{});}
      else {$("empty").textContent="The room is live, but the host has not connected a video source yet.";}
      const wsUrl=(location.protocol==="https:"?"wss://":"ws://")+location.host+"/?token="+encodeURIComponent(token)+"&liveSessionId="+encodeURIComponent(roomId);
      socket=new WebSocket(wsUrl);
      socket.onopen=()=>{$("state").textContent="Connected";};
      socket.onclose=()=>{$("state").textContent="Disconnected";};
      socket.onerror=()=>{$("state").textContent="Connection error";};
      socket.onmessage=e=>{
        let msg;try{msg=JSON.parse(e.data)}catch{return}
        if(msg.event==="live.telemetry"){
          const d=msg.data||{};$("player").textContent=d.name||"Player";$("device").textContent=d.device||"Device unknown";
          $("icon").textContent=String(d.iconId??1);$("icon").title=d.iconType||"cube";$("cps").textContent=String(d.cps??0);
          if(d.tap&&Number.isFinite(d.tap.x)&&Number.isFinite(d.tap.y)){
            const stage=$("stage"),dot=document.createElement("i");dot.className="tap";dot.style.left=(d.tap.x*100)+"%";dot.style.top=(d.tap.y*100)+"%";stage.appendChild(dot);setTimeout(()=>dot.remove(),550);
          }
        }else if(msg.event==="live.ended"){$("state").textContent="Stream ended";}
      };
    }catch(e){$("state").textContent=e.message||"Unable to join";}
  }
  start();
  </script></body></html>`);
});

app.get("/v1/live/capabilities",auth,(_req,res)=>res.json({rooms:true,signaling:true,videoTransport:false,nativeCapture:"not-available-in-geode-mod"}));
app.get("/v1/live/sessions",auth,asyncRoute(async(_req,res)=>{
  const result=await pool.query("SELECT s.id,s.title,s.host_id,p.display_name AS host_name,s.party_id,s.playback_url,s.created_at,(SELECT count(*)::int FROM live_viewers v WHERE v.session_id=s.id) AS viewers FROM live_sessions s JOIN players p ON p.id=s.host_id WHERE s.status='live' ORDER BY s.created_at DESC LIMIT 50");
  res.json({sessions:result.rows,transportConfigured:false,signalingConfigured:true});
}));
app.post("/v1/live/sessions/:id/join",auth,asyncRoute(async(req,res)=>{
  const session=await pool.query("SELECT id,host_id,party_id,playback_url FROM live_sessions WHERE id=$1 AND status='live'",[req.params.id]);
  if(!session.rowCount)return res.status(404).json({error:"Live session ended."});
  if(session.rows[0].party_id&&!await requirePartyMember(session.rows[0].party_id,req.player.sub))return res.status(403).json({error:"This party stream is private."});
  await pool.query("INSERT INTO live_viewers(session_id,player_id) VALUES($1,$2) ON CONFLICT DO NOTHING",[req.params.id,req.player.sub]);
  res.json({ok:true,playbackUrl:session.rows[0].playback_url,transportConfigured:false,signalingConfigured:true});
}));
app.post("/v1/live/sessions/:id/telemetry",auth,asyncRoute(async(req,res)=>{
  const session=await pool.query("SELECT id,host_id,status FROM live_sessions WHERE id=$1",[req.params.id]);
  if(!session.rowCount||session.rows[0].status!=="live")return res.status(404).json({error:"Live session is not active."});
  if(session.rows[0].host_id!==req.player.sub)return res.status(403).json({error:"Only the stream host can send telemetry."});
  const device=String(req.body?.device||"Unknown device").slice(0,32);
  const iconType=String(req.body?.iconType||"cube").slice(0,16);
  const iconId=Math.max(0,Math.min(999,Number(req.body?.iconId)||0));
  const tap=req.body?.tap&&typeof req.body.tap==="object"?req.body.tap:null;
  const key=req.params.id+":"+req.player.sub,now=Date.now();
  const times=(liveHttpTapTimes.get(key)||[]).filter(t=>now-t<1000);
  let tapData=null;
  if(tap){
    const x=Number(tap.x),y=Number(tap.y);
    if(!Number.isFinite(x)||!Number.isFinite(y)||x<0||x>1||y<0||y>1)return res.status(400).json({error:"Tap coordinates must be normalized from 0 to 1."});
    const count=Math.max(1,Math.min(10,Number(req.body?.tapCount)||1));
    if(times.length+count>30)return res.status(429).json({error:"Telemetry rate limit reached."});
    for(let i=0;i<count;i++)times.push(now);
    tapData={x,y,at:now};
  }
  liveHttpTapTimes.set(key,times);
  const payload={playerId:req.player.sub,name:req.player.name,device,iconType,iconId,cps:times.length,tap:tapData};
  broadcastLive(req.params.id,"live.telemetry",payload);
  res.json({ok:true,cps:times.length});
}));
app.post("/v1/live/sessions/:id/end",auth,asyncRoute(async(req,res)=>{
  const result=await pool.query("UPDATE live_sessions SET status='ended',ended_at=now() WHERE id=$1 AND host_id=$2 AND status='live' RETURNING id",[req.params.id,req.player.sub]);
  if(!result.rowCount)return res.status(403).json({error:"Only the host can end this stream."});
  broadcastLive(req.params.id,"live.ended",{sessionId:req.params.id,hostId:req.player.sub});
  res.json({ok:true});
}));

server.on("upgrade",(request,socket,head)=>{
  const url=new URL(request.url,"http://localhost");
  const token=url.searchParams.get("token");
  const raceId=url.searchParams.get("raceId");
  const partyId=url.searchParams.get("partyId");
  const editorSessionId=url.searchParams.get("editorSessionId");
  const liveSessionId=url.searchParams.get("liveSessionId");
  try{
    const player=jwt.verify(token,JWT_SECRET,{issuer:"gdplus"});
    const channels=[raceId,partyId,editorSessionId,liveSessionId].filter(Boolean);
    if(channels.length!==1)throw new Error("Choose one channel.");
    request.player=player;request.raceId=raceId;request.partyId=partyId;request.editorSessionId=editorSessionId;request.liveSessionId=liveSessionId;
    wss.handleUpgrade(request,socket,head,ws=>wss.emit("connection",ws,request));
  }catch{socket.write("HTTP/1.1 401 Unauthorized\r\n\r\n");socket.destroy();}
});
wss.on("connection",async(ws,request)=>{
  const {player,raceId,partyId,editorSessionId,liveSessionId}=request;
  try {
    if(raceId){
      const member=await pool.query("SELECT 1 FROM race_players WHERE race_id=$1 AND player_id=$2",[raceId,player.sub]);
      if(!member.rowCount){ws.close(1008,"Join the race first");return;}
      ws.raceId=raceId;
      ws.send(JSON.stringify({event:"race.snapshot",data:await raceSnapshot(raceId)}));
    } else if (partyId) {
      const member=await requirePartyMember(partyId,player.sub);
      if(!member){ws.close(1008,"Join the party first");return;}
      ws.partyId=partyId;
      ws.send(JSON.stringify({event:"party.ready",data:{partyId}}));
    } else if (liveSessionId) {
      const live=await pool.query("SELECT id,host_id,party_id,title,status FROM live_sessions WHERE id=$1",[liveSessionId]);
      if(!live.rowCount||live.rows[0].status!=="live"){ws.close(1008,"Live session has ended");return;}
      const session=live.rows[0];
      if(session.party_id&&!await requirePartyMember(session.party_id,player.sub)){ws.close(1008,"This stream is private");return;}
      ws.liveSessionId=liveSessionId;
      ws.liveRole=session.host_id===player.sub?"host":"viewer";
      ws.send(JSON.stringify({event:"live.ready",data:{sessionId:liveSessionId,title:session.title,role:ws.liveRole}}));
      broadcastLive(liveSessionId,"live.viewer.joined",{playerId:player.sub,name:player.name,role:ws.liveRole},ws);
    } else {
      const member=await pool.query("SELECT role FROM editor_session_members WHERE session_id=$1 AND player_id=$2",[editorSessionId,player.sub]);
      if(!member.rowCount){ws.close(1008,"Join the collaboration first");return;}
      ws.editorSessionId=editorSessionId;
      const session=await pool.query("SELECT revision FROM editor_sessions WHERE id=$1 AND status='open'",[editorSessionId]);
      if(!session.rowCount){ws.close(1008,"Collaboration is closed");return;}
      ws.send(JSON.stringify({event:"editor.ready",data:{sessionId:editorSessionId,revision:Number(session.rows[0].revision)}}));
    }
    ws.playerId=player.sub;
    ws.voiceState="idle";
    ws.on("message",(raw,isBinary)=>{
      // Party voice media is relayed as small binary PCM frames. The server
      // never stores or decodes audio; it only forwards frames to other
      // authenticated members of the same party.
      if(isBinary){
        if(!ws.partyId || !Buffer.isBuffer(raw) || raw.length<1 || raw.length>1200)return;
        const now=Date.now();
        ws.voiceAudioTimes=Array.isArray(ws.voiceAudioTimes)?ws.voiceAudioTimes.filter(t=>now-t<1000):[];
        if(ws.voiceAudioTimes.length>=60)return;
        ws.voiceAudioTimes.push(now);
        for(const peer of wss.clients){
          if(peer!==ws&&peer.readyState===1&&peer.partyId===ws.partyId){
            peer.send(raw,{binary:true});
          }
        }
        return;
      }
      try{
        const msg=JSON.parse(raw.toString());
        if(msg.event==="ping"){ws.send(JSON.stringify({event:"pong",data:{at:Date.now()}}));return;}
        if(ws.partyId){
          const data=msg.data&&typeof msg.data==="object"?msg.data:{};
          if(msg.event==="party.voice.signal"){
            // Relay WebRTC setup messages only; audio media never passes through this server.
            const signal=data.signal;
            if(!signal||typeof signal!=="object")return;
            const encoded=JSON.stringify(signal);
            if(encoded.length>16000)return;
            const kind=String(signal.type||"");
            if(!["offer","answer","candidate"].includes(kind))return;
            const now=Date.now();
            ws.voiceSignalTimes=Array.isArray(ws.voiceSignalTimes)?ws.voiceSignalTimes.filter(t=>now-t<10000):[];
            if(ws.voiceSignalTimes.length>=30)return;
            ws.voiceSignalTimes.push(now);
            const target=typeof data.to==="string"?data.to:"";
            if(target){
              for(const peer of wss.clients){
                if(peer!==ws&&peer.readyState===1&&peer.partyId===ws.partyId&&peer.playerId===target){
                  peer.send(JSON.stringify({event:"party.voice.signal",data:{from:player.sub,signal}}));
                }
              }
            } else {
              broadcastParty(ws.partyId,"party.voice.signal",{from:player.sub,signal},ws);
            }
          } else if(msg.event==="party.voice.state"){
            const state=["muted","speaking","idle"].includes(data.state)?data.state:"idle";
            ws.voiceState=state;
            broadcastParty(ws.partyId,"party.voice.state",{playerId:player.sub,name:player.name,state},ws);
          }
          return;
        }
        if(ws.liveSessionId){
          const data=msg.data&&typeof msg.data==="object"?msg.data:{};
          if(msg.event==="live.chat"){
            const body=String(data.body||"").trim().slice(0,300);
            if(body)broadcastLive(ws.liveSessionId,"live.chat",{playerId:player.sub,name:player.name,body,at:Date.now()});
          } else if(msg.event==="live.signal"&&ws.liveRole==="host"){
            const signal=data.signal;
            if(signal&&typeof signal==="object")broadcastLive(ws.liveSessionId,"live.signal",{from:player.sub,signal},ws);
          } else if(msg.event==="live.signal"&&ws.liveRole==="viewer"){
            const signal=data.signal;
            if(signal&&typeof signal==="object")broadcastLive(ws.liveSessionId,"live.signal",{from:player.sub,signal},ws);
          } else if(msg.event==="live.telemetry"&&ws.liveRole==="host"){
            const device=String(data.device||"Unknown device").slice(0,32);
            const iconType=String(data.iconType||"cube").slice(0,16);
            const iconId=Math.max(0,Math.min(999,Number(data.iconId)||0));
            const tap=data.tap&&typeof data.tap==="object"?data.tap:null;
            const now=Date.now();
            ws.liveTapTimes=Array.isArray(ws.liveTapTimes)?ws.liveTapTimes.filter(t=>now-t<1000):[];
            if(tap){
              const x=Number(tap.x),y=Number(tap.y);
              if(Number.isFinite(x)&&Number.isFinite(y)&&x>=0&&x<=1&&y>=0&&y<=1){
                ws.liveTapTimes.push(now);
                broadcastLive(ws.liveSessionId,"live.telemetry",{playerId:player.sub,name:player.name,device,iconType,iconId,cps:ws.liveTapTimes.length,tap:{x,y,at:now}});
              }
            } else {
              broadcastLive(ws.liveSessionId,"live.telemetry",{playerId:player.sub,name:player.name,device,iconType,iconId,cps:ws.liveTapTimes.length});
            }
          }
          return;
        }
        if(!ws.editorSessionId)return;
        const data=msg.data&&typeof msg.data==="object"?msg.data:{};
        if(msg.event==="editor.cursor"||msg.event==="editor.selection"){
          const x=Number(data.x),y=Number(data.y);
          if(!Number.isFinite(x)||!Number.isFinite(y)||Math.abs(x)>100000||Math.abs(y)>100000)return;
          broadcastEditor(ws.editorSessionId,msg.event,{playerId:player.sub,name:player.name,x,y,objectIds:Array.isArray(data.objectIds)?data.objectIds.slice(0,100).map(v=>String(v).slice(0,80)):[]});
        }
      }catch{}
    });
    ws.on("close",()=>{
      if(ws.partyId&&ws.voiceState&&ws.voiceState!=="idle"){
        broadcastParty(ws.partyId,"party.voice.state",{playerId:player.sub,name:player.name,state:"idle"});
      }
      if(ws.liveSessionId)broadcastLive(ws.liveSessionId,"live.viewer.left",{playerId:player.sub,name:player.name});
    });
  } catch { ws.close(1011,"Unable to authorize channel"); }
});
app.use((err,_req,res,_next)=>{console.error(err);res.status(500).json({error:"GD+ service error"});});
pool.query(`
  CREATE TABLE IF NOT EXISTS editor_session_chat (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    session_id UUID NOT NULL REFERENCES editor_sessions(id) ON DELETE CASCADE,
    player_id UUID NOT NULL REFERENCES players(id) ON DELETE CASCADE,
    body VARCHAR(500) NOT NULL,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now()
  );
  CREATE INDEX IF NOT EXISTS editor_session_chat_timeline_idx
    ON editor_session_chat(session_id,created_at DESC);
`).then(()=>{
  server.listen(PORT,()=>console.log(`GD+ Race API listening on ${PORT}`));
}).catch(error=>{
  console.error("GD+ editor collaboration schema initialization failed",error);
  process.exit(1);
});
