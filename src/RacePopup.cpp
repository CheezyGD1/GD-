#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
#include <Geode/cocos/extensions/network/WebSocket.h>
#endif
#include <charconv>
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <string>

using namespace geode::prelude;

void showGDPlusFriendsPopup();

#if defined(GEODE_IS_IOS)
class RaceSocketDelegate {};
#else
using RaceSocketDelegate = cocos2d::extension::WebSocket::Delegate;
#endif

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
enum class RequestKind { None, Session, QuickMatch, CreateRoom, OpenRooms, History, RaceInvite, RaceInvites, AcceptRaceInvite, DeclineRaceInvite, SetLevel, StartRace, RoomStatus, PollRoom };

class RacePopup : public Popup, public RaceSocketDelegate {
    async::TaskHolder<web::WebResponse> m_listener;
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
    cocos2d::extension::WebSocket* m_socket=nullptr;
#endif
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_roomInfo = nullptr;
    CCTextInputNode* m_levelInput = nullptr;
    CCTextInputNode* m_friendIdInput = nullptr;
    std::string m_token;
    std::string m_roomId;
    std::string m_firstRaceInvite;
    RequestKind m_request = RequestKind::None;
    bool m_requestPending = false;
    int m_pendingLevelId = 0;

    void setStatus(std::string const& text) {
        if (m_status) m_status->setString(text.c_str());
    }

    void send(std::string const& method, std::string const& path, RequestKind kind, std::string const& body = {}) {
        m_request = kind;
        m_requestPending = true;
        setStatus("Connecting...");
        web::WebRequest request;
        request.header("Accept", "application/json");
        if (!m_token.empty()) request.header("Authorization", "Bearer " + m_token);

        if (method == "GET") {
            m_listener.spawn(request.get(std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        } else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.spawn(request.send(method, std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        }
    }

    void ensureSession() {
        if (!m_token.empty()) {
            if (!m_roomId.empty()) send("GET", "/v1/races/" + m_roomId, RequestKind::RoomStatus);
            else loadRooms();
            return;
        }
        send("POST", "/v1/session", RequestKind::Session, R"({"displayName":"GD+ Player"})");
    }

    void connectRaceSocket() {
#if defined(GEODE_IS_IOS)
        setStatus("Race lobby connected. Live socket updates are unavailable on this iOS SDK; polling remains active.");
#else
        if (m_token.empty() || m_roomId.empty()) return;
        if (m_socket) { m_socket->close(); delete m_socket; m_socket = nullptr; }
        auto url = std::string("wss://gdplus-race-api.onrender.com/?raceId=") + m_roomId + "&token=" + m_token;
        m_socket = new cocos2d::extension::WebSocket();
        if (!m_socket->init(*this, url)) {
            delete m_socket;
            m_socket = nullptr;
            setStatus("Live race updates unavailable; Refresh still works.");
        }
#endif
    }
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
    void onOpen(cocos2d::extension::WebSocket*) override { setStatus("Connected to live race updates."); }
    void onMessage(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::Data const& message) override {
        if (!message.bytes || message.len <= 0) return;
        auto parsed = matjson::parse(std::string(message.bytes, static_cast<size_t>(message.len)));
        if (!parsed) return;
        auto event = parsed.unwrap()["event"].asString();
        if (event && event.unwrap().rfind("race.", 0) == 0 && !m_requestPending) onRefresh(nullptr);
    }
    void onClose(cocos2d::extension::WebSocket*) override { setStatus("Race realtime connection closed."); }
    void onError(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::ErrorCode) override {
        setStatus("Race realtime error; Refresh still works.");
    }
#endif
    ~RacePopup() override {
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
        if (m_socket) { m_socket->close(); delete m_socket; m_socket = nullptr; }
#endif
    }
    void loadRooms() {
        send("GET", "/v1/races/open", RequestKind::OpenRooms);
    }

    void onFriends(CCObject*) { showGDPlusFriendsPopup(); }
    void onHistory(CCObject*) {
        if (m_token.empty()) return ensureSession();
        send("GET", "/v1/races/history", RequestKind::History);
    }

    void onQuickMatch(CCObject*) {
        if (m_token.empty()) return ensureSession();
        send("POST", "/v1/races/quick-match", RequestKind::QuickMatch,
             R"({"levelId":null,"levelName":"Choose a level"})");
    }

    void onCreateRoom(CCObject*) {
        if (m_token.empty()) return ensureSession();
        send("POST", "/v1/races", RequestKind::CreateRoom, R"({"maxPlayers":8})");
    }

    void onSetLevel(CCObject*) {
        if (m_token.empty() || m_roomId.empty() || !m_levelInput) return;
        auto raw = std::string(m_levelInput->getString());
        int levelId = 0;
        auto result = std::from_chars(raw.data(), raw.data() + raw.size(), levelId);
        if (raw.empty() || result.ec != std::errc{} || result.ptr != raw.data() + raw.size() || levelId <= 0) {
            setStatus("Enter a valid numeric Geometry Dash level ID.");
            return;
        }
        m_pendingLevelId = levelId;
        auto body = fmt::format(R"({{"levelId":{} ,"levelName":"Level #{}"}})", levelId, levelId);
        send("PATCH", "/v1/races/" + m_roomId + "/level", RequestKind::SetLevel, body);
    }

    void onRaceInvites(CCObject*) {
        if(m_token.empty())return ensureSession();
        send("GET","/v1/race-invites",RequestKind::RaceInvites);
    }
    void onAcceptRaceInvite(CCObject*) {
        if(m_firstRaceInvite.empty()){setStatus("No pending race invite. Refresh invites first.");return;}
        send("POST","/v1/race-invites/"+m_firstRaceInvite+"/accept",RequestKind::AcceptRaceInvite,"{}");
    }
    void onDeclineRaceInvite(CCObject*) {
        if(m_firstRaceInvite.empty()){setStatus("No pending race invite. Refresh invites first.");return;}
        send("POST","/v1/race-invites/"+m_firstRaceInvite+"/decline",RequestKind::DeclineRaceInvite,"{}");
    }
    void onInviteFriend(CCObject*) {
        if (m_token.empty() || m_roomId.empty() || !m_friendIdInput) return;
        auto id=std::string(m_friendIdInput->getString());
        if(id.size()!=36){setStatus("Enter your friend's 36-character GD+ ID.");return;}
        send("POST","/v1/races/"+m_roomId+"/invites",RequestKind::RaceInvite,
            fmt::format(R"({{"playerId":"{}"}})",id));
    }

    void onStartRace(CCObject*) {
        if (m_token.empty() || m_roomId.empty()) return;
        send("POST", "/v1/races/" + m_roomId + "/start", RequestKind::StartRace, "{}");
    }

    void onPoll(float) {
        if (m_token.empty() || m_roomId.empty() || m_requestPending) return;
        send("GET", "/v1/races/" + m_roomId, RequestKind::PollRoom);
    }

    void onRefresh(CCObject*) {
        if (m_token.empty()) return ensureSession();
        if (!m_roomId.empty()) {
            send("GET", "/v1/races/" + m_roomId, RequestKind::RoomStatus);
            return;
        }
        loadRooms();
    }

    void onTask(web::WebResponse response) {
        m_requestPending = false;
        if (!response.ok()) {
            if (response.code() == 401) {
                m_token.clear();
                Mod::get()->setSavedValue("gdplus-race-token", std::string{});
                setStatus("Session expired. Tap Refresh to reconnect.");
            } else if (response.code() == 404 && (m_request == RequestKind::RoomStatus || m_request == RequestKind::PollRoom)) {
                m_roomId.clear();
                Mod::get()->setSavedValue("gdplus-race-room", std::string{});
                Mod::get()->setSavedValue("gdplus-race-status", std::string{});
                setStatus("Saved race room expired. Looking for open rooms...");
                loadRooms();
            } else {
                setStatus(fmt::format("Server error ({})", response.code()));
            }
            return;
        }

        auto parsed = response.json();
        if (!parsed) {
            setStatus("Couldn't read the server response.");
            return;
        }
        auto data = parsed.unwrap();

        if (m_request == RequestKind::Session) {
            auto token = data["token"].asString();
            if (!token) {
                setStatus("Sign-in response was missing a session token.");
                return;
            }
            m_token = token.unwrap();
            Mod::get()->setSavedValue("gdplus-race-token", m_token);
            ensureSession();
            return;
        }

        if (m_request == RequestKind::RaceInvites) {
            auto invites=data["invites"].asArray();
            m_firstRaceInvite.clear();
            std::string summary="RACE INVITATIONS\n\n";
            if(invites)for(auto const& invite:invites.unwrap()){
                auto id=invite["id"].asString();auto sender=invite["sender_name"].asString();
                auto level=invite["level_name"].asString();
                if(m_firstRaceInvite.empty()&&id)m_firstRaceInvite=id.unwrap();
                summary+=fmt::format("{} invited you — {}\n",sender?sender.unwrap():"Friend",level?level.unwrap():"Level not selected");
            }
            if(!invites||invites.unwrap().empty())summary+="No pending race invitations.";
            if(m_roomInfo)m_roomInfo->setString(summary.c_str());
            setStatus(fmt::format("{} pending race invitation(s).",invites?invites.unwrap().size():0));
            return;
        }
        if (m_request == RequestKind::AcceptRaceInvite) {
            auto id=data["race"]["id"].asString();
            if(id){m_roomId=id.unwrap();Mod::get()->setSavedValue("gdplus-race-room",m_roomId);connectRaceSocket();}
            m_firstRaceInvite.clear();
            setStatus("Joined your friend's race lobby.");
            return;
        }
        if (m_request == RequestKind::DeclineRaceInvite) {
            m_firstRaceInvite.clear();setStatus("Race invitation declined.");return;
        }

        if (m_request == RequestKind::RaceInvite) {
            setStatus("Race invitation sent to your friend.");
            return;
        }

        if (m_request == RequestKind::QuickMatch || m_request == RequestKind::CreateRoom) {
            auto id = data["race"]["id"].asString();
            if (id) {
                m_roomId = id.unwrap();
                Mod::get()->setSavedValue("gdplus-race-room", m_roomId);
                connectRaceSocket();
            }
            auto status = data["race"]["status"].asString();
            auto count = data["race"]["players"].asArray();
            size_t players = count ? count.unwrap().size() : 0;
            if (m_roomInfo) {
                m_roomInfo->setString(fmt::format("ROOM: {}\nPLAYERS: {}/8\nSTATUS: {}",
                    m_roomId.substr(0, 8), players, status ? status.unwrap() : "waiting").c_str());
            }
            Mod::get()->setSavedValue("gdplus-race-status", std::string("waiting"));
            setStatus(m_request == RequestKind::CreateRoom
                ? "Room created. Waiting for racers."
                : "Matchmaking complete. Waiting for another racer.");
            return;
        }

        if (m_request == RequestKind::SetLevel || m_request == RequestKind::StartRace || m_request == RequestKind::RoomStatus || m_request == RequestKind::PollRoom) {
            auto raceStatus = data["race"]["status"].asString();
            auto levelName = data["race"]["levelName"].asString();
            auto winnerId = data["race"]["winnerId"].asString();
            auto startAtMs = data["race"]["startAtMs"].asInt();
            auto levelId = data["race"]["levelId"].asInt();
            if (startAtMs && startAtMs.unwrap() > 0) {
                Mod::get()->setSavedValue("gdplus-race-start-at-ms", static_cast<int64_t>(startAtMs.unwrap()));
            }
            if (levelId && levelId.unwrap() > 0) {
                Mod::get()->setSavedValue("gdplus-race-level", static_cast<int>(levelId.unwrap()));
            }
            auto playersNow = data["race"]["players"].asArray();
            size_t playerCount = playersNow ? playersNow.unwrap().size() : 0;
            std::string racerLines;
            if (playersNow) {
                for (auto const& player : playersNow.unwrap()) {
                    auto name = player["name"].asString();
                    auto progress = player["progress"].asInt();
                    auto attempts = player["attempts"].asInt();
                    auto place = player["place"].asInt();
                    auto finished = player["finished"].asBool();
                    auto racerName = name ? name.unwrap() : "Player";
                    if (finished && place && place.unwrap() > 0) {
                        racerLines += fmt::format("\n#{} {} — FINISHED ({} attempts)",
                            place.unwrap(), racerName, attempts ? attempts.unwrap() : 0);
                    } else {
                        racerLines += fmt::format("\n{}: {}% ({} attempts)",
                            racerName, progress ? progress.unwrap() : 0, attempts ? attempts.unwrap() : 0);
                    }
                }
            }
            if (m_roomInfo) {
                m_roomInfo->setString(fmt::format("ROOM: {}\nLEVEL: {}\nPLAYERS: {}/8\nSTATUS: {}{}",
                    m_roomId.substr(0, 8), levelName ? levelName.unwrap() : "Not selected",
                    playerCount, raceStatus ? raceStatus.unwrap() : "waiting", racerLines).c_str());
            }
            if (raceStatus) Mod::get()->setSavedValue("gdplus-race-status", raceStatus.unwrap());
            if (m_request == RequestKind::SetLevel) {
                Mod::get()->setSavedValue("gdplus-race-level", m_pendingLevelId);
                setStatus("Level saved. Get at least 2 racers, then start.");
            }
            else if (m_request == RequestKind::StartRace) {
                Mod::get()->setSavedValue("gdplus-race-status", std::string("countdown"));
                setStatus("10-second countdown started! Preparing the level for everyone.");
            }
            else if (raceStatus && raceStatus.unwrap() == "waiting" && startAtMs && startAtMs.unwrap() > 0) {
                auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                auto seconds = std::max<int64_t>(0, (startAtMs.unwrap() - now + 999) / 1000);
                setStatus(fmt::format("Synchronized start in {} second(s). Preparing level...", seconds));
            }
            else if (raceStatus && raceStatus.unwrap() == "racing") {
                Mod::get()->setSavedValue("gdplus-race-status", std::string("racing"));
                setStatus("Race is live! Launching the selected level...");
            }
            else if (raceStatus && raceStatus.unwrap() == "finished") {
                setStatus(winnerId && !winnerId.unwrap().empty()
                    ? fmt::format("Race complete! Winner ID: {}", winnerId.unwrap())
                    : "Race complete! Final standings are shown above.");
            }
            else if (m_request == RequestKind::RoomStatus) setStatus("Room refreshed.");
            return;
        }


        if (m_request == RequestKind::History) {
            auto stats=data["stats"];
            auto races=stats["races"].asInt(); auto wins=stats["wins"].asInt();
            auto finishes=stats["finishes"].asInt(); auto avg=stats["avgAttempts"].asDouble();
            auto best=stats["bestProgress"].asInt();
            std::string summary=fmt::format("RACE RECORD\n{} races • {} wins • {} finishes\nAvg attempts: {} • Best: {}%\n",
                races ? races.unwrap() : 0,wins ? wins.unwrap() : 0,finishes ? finishes.unwrap() : 0,
                avg ? avg.unwrap() : 0.0,best ? best.unwrap() : 0);
            auto history=data["history"].asArray();
            if(history) for(auto const& item:history.unwrap()) {
                auto level=item["level_name"].asString(); auto place=item["finish_place"].asInt();
                auto attempts=item["attempts"].asInt(); auto winner=item["winner_name"].asString();
                summary+=fmt::format("\n{} — #{} • {} attempts • winner {}",
                    level ? level.unwrap() : "Level",place ? place.unwrap() : 0,
                    attempts ? attempts.unwrap() : 0,winner ? winner.unwrap() : "Unknown");
            }
            if(!history || history.unwrap().empty()) summary+="\nNo completed races yet.";
            if(m_roomInfo)m_roomInfo->setString(summary.c_str());
            setStatus("Race history loaded.");
            return;
        }

        if (m_request == RequestKind::OpenRooms) {
            auto races = data["races"].asArray();
            size_t count = races ? races.unwrap().size() : 0;
            setStatus(fmt::format("{} open race room(s). Tap Quick Match to join one.", count));
            if (m_roomInfo && m_roomId.empty()) m_roomInfo->setString("No active room selected.");
        }
    }

    bool init() override {
        if (!Popup::init(360.f, 305.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        this->setTitle("GD+ RACE");

        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        m_roomId = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");

        auto intro = CCLabelBMFont::create("Find racers. Retry as many times as you need.", "chatFont.fnt");
        intro->setScale(.48f);
        m_mainLayer->addChildAtPosition(intro, Anchor::Top, {0.f, -42.f});

        m_status = CCLabelBMFont::create("Connecting to GD+ Race...", "chatFont.fnt");
        m_status->setScale(.48f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Center, {0.f, 48.f});

        m_roomInfo = CCLabelBMFont::create("No active room selected.", "bigFont.fnt");
        m_roomInfo->setScale(.48f);
        m_mainLayer->addChildAtPosition(m_roomInfo, Anchor::Center, {0.f, -4.f});

        m_levelInput = CCTextInputNode::create(112.f, 30.f, "Level ID", "bigFont.fnt");
        m_levelInput->setLabelPlaceholderColor(ccc3(170, 170, 170));
        m_mainLayer->addChildAtPosition(m_levelInput, Anchor::Center, {-95.f, -58.f});
        m_friendIdInput = CCTextInputNode::create(175.f, 26.f, "Friend GD+ ID", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_friendIdInput, Anchor::Center, {100.f, -58.f});

        auto saveLevel = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Set Level", "goldFont.fnt", "GJ_button_02.png", .62f),
            this, menu_selector(RacePopup::onSetLevel));
        auto start = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Start Race", "goldFont.fnt", "GJ_button_01.png", .62f),
            this, menu_selector(RacePopup::onStartRace));
        m_buttonMenu->addChildAtPosition(saveLevel, Anchor::Bottom, {-90.f, 54.f});
        m_buttonMenu->addChildAtPosition(start, Anchor::Bottom, {90.f, 54.f});

        auto friends = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Friends", "goldFont.fnt", "GJ_button_02.png", .58f),
            this, menu_selector(RacePopup::onFriends));
        m_buttonMenu->addChildAtPosition(friends, Anchor::Top, {128.f, -66.f});
        auto history = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("History", "goldFont.fnt", "GJ_button_02.png", .58f),
            this, menu_selector(RacePopup::onHistory));
        m_buttonMenu->addChildAtPosition(history, Anchor::Top, {-128.f, -66.f});

        auto quick = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Quick Match", "goldFont.fnt", "GJ_button_01.png", .75f),
            this, menu_selector(RacePopup::onQuickMatch));
        auto create = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Create Room", "goldFont.fnt", "GJ_button_02.png", .75f),
            this, menu_selector(RacePopup::onCreateRoom));
        auto refresh = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Refresh", "goldFont.fnt", "GJ_button_04.png", .65f),
            this, menu_selector(RacePopup::onRefresh));
        m_buttonMenu->addChildAtPosition(quick, Anchor::Bottom, {-105.f, 20.f});
        m_buttonMenu->addChildAtPosition(create, Anchor::Bottom, {105.f, 20.f});
        m_buttonMenu->addChildAtPosition(refresh, Anchor::Bottom, {-105.f, -18.f});
        auto invite = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Invite Friend", "goldFont.fnt", "GJ_button_01.png", .58f),
            this, menu_selector(RacePopup::onInviteFriend));
        m_buttonMenu->addChildAtPosition(invite, Anchor::Bottom, {105.f, -18.f});
        auto inbox = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Invites", "goldFont.fnt", "GJ_button_02.png", .52f),
            this, menu_selector(RacePopup::onRaceInvites));
        auto acceptInvite = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Accept", "goldFont.fnt", "GJ_button_01.png", .52f),
            this, menu_selector(RacePopup::onAcceptRaceInvite));
        auto declineInvite = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Decline", "goldFont.fnt", "GJ_button_04.png", .52f),
            this, menu_selector(RacePopup::onDeclineRaceInvite));
        m_buttonMenu->addChildAtPosition(inbox, Anchor::Bottom, {-105.f, -48.f});
        m_buttonMenu->addChildAtPosition(acceptInvite, Anchor::Bottom, {0.f, -48.f});
        m_buttonMenu->addChildAtPosition(declineInvite, Anchor::Bottom, {105.f, -48.f});

        if (!m_roomId.empty()) connectRaceSocket();
        this->schedule(schedule_selector(RacePopup::onPoll), 3.f);
        ensureSession();
        return true;
    }

public:
    static RacePopup* create() {
        auto ret = new RacePopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};
}

void showGDPlusRacePopup() {
    if (auto popup = RacePopup::create()) popup->show();
}
