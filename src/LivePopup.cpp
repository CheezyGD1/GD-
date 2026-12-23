#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <string>

using namespace geode::prelude;

namespace {
constexpr char const* API = "https://gdplus-race-api.onrender.com";
enum class LiveRequest { None, Session, List, Create, Join, End };

std::string escapeLiveJson(std::string const& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\' || c == '"') out += '\\';
        if (c == '\n' || c == '\r') continue;
        out += c;
    }
    return out;
}

class LivePopup : public Popup {
    async::TaskHolder<web::WebResponse> m_listener;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_rooms = nullptr;
    CCTextInputNode* m_title = nullptr;
    CCTextInputNode* m_playback = nullptr;
    CCTextInputNode* m_roomId = nullptr;
    std::string m_token;
    std::string m_activeRoom;
    LiveRequest m_request = LiveRequest::None;
    bool m_pending = false;

    void status(std::string const& value) {
        if (m_status) m_status->setString(value.c_str());
    }
    void send(std::string const& method, std::string const& path, LiveRequest kind, std::string const& body = {}) {
        if (m_pending) return;
        m_pending = true;
        m_request = kind;
        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + m_token);
        if (method == "GET") m_listener.spawn(request.get(std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.spawn(request.send(method, std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        }
        status("Contacting GD+ Live...");
    }
    void connect() {
        if (!m_token.empty()) { refresh(); return; }
        m_pending = true;
        m_request = LiveRequest::Session;
        web::WebRequest request;
        request.header("Content-Type", "application/json");
        request.bodyString(R"({"displayName":"GD+ Player"})");
        m_listener.spawn(request.send("POST", std::string(API) + "/v1/session"), [this](web::WebResponse response) { onTask(std::move(response)); });
    }
    void refresh() { send("GET", "/v1/live/sessions", LiveRequest::List); }
    void onRefresh(CCObject*) { refresh(); }
    void onCreate(CCObject*) {
        auto title = m_title ? std::string(m_title->getString()) : "";
        auto playback = m_playback ? std::string(m_playback->getString()) : "";
        if (title.empty()) title = "GD+ Live";
        if (!playback.empty() && playback.rfind("https://", 0) != 0) {
            status("Playback URL must start with https://");
            return;
        }
        auto body = fmt::format(R"({{"title":"{}","playbackUrl":{}}})",
            escapeLiveJson(title), playback.empty() ? "null" : "\"" + escapeLiveJson(playback) + "\"");
        send("POST", "/v1/live/sessions", LiveRequest::Create, body);
    }
    void onJoin(CCObject*) {
        auto id = m_roomId ? std::string(m_roomId->getString()) : "";
        if (id.empty()) { status("Enter a live room ID first."); return; }
        m_activeRoom = id;
        send("POST", "/v1/live/sessions/" + id + "/join", LiveRequest::Join, "{}");
    }
    void onView(CCObject*) {
        if (m_activeRoom.empty()) { status("Create or join a live room first."); return; }
        web::openLinkInBrowser(std::string(API) + "/live/" + m_activeRoom);
    }
    void onEnd(CCObject*) {
        auto id = m_roomId ? std::string(m_roomId->getString()) : m_activeRoom;
        if (id.empty()) { status("Enter the room ID you host."); return; }
        send("POST", "/v1/live/sessions/" + id + "/end", LiveRequest::End, "{}");
    }
    void onTask(web::WebResponse response) {
        m_pending = false;
        if (!response.ok()) { status(fmt::format("GD+ Live error ({})", response.code())); return; }
        auto parsed = response.json();
        if (!parsed) { status("Couldn't read the Live response."); return; }
        auto data = parsed.unwrap();
        switch (m_request) {
            case LiveRequest::Session: {
                auto token = data["token"].asString();
                if (!token) { status("Could not create a GD+ session."); return; }
                m_token = token.unwrap();
                Mod::get()->setSavedValue("gdplus-race-token", m_token);
                refresh();
                return;
            }
            case LiveRequest::List: {
                std::string output = "LIVE ROOMS\n\n";
                auto sessions = data["sessions"].asArray();
                if (sessions) for (auto const& room : sessions.unwrap()) {
                    auto id = room["id"].asString();
                    auto title = room["title"].asString();
                    auto host = room["host_name"].asString();
                    auto viewers = room["viewers"].asInt();
                    output += fmt::format("{}\nby {}  |  {} viewers\nID: {}\n\n",
                        title ? title.unwrap() : "GD+ Live",
                        host ? host.unwrap() : "Player",
                        viewers ? viewers.unwrap() : 0,
                        id ? id.unwrap() : "unknown");
                }
                if (!sessions || sessions.unwrap().empty()) output += "Nobody is live right now.\n";
                if (m_rooms) m_rooms->setString(output.c_str());
                status("Live room list updated.");
                return;
            }
            case LiveRequest::Create: {
                auto room = data["session"];
                auto id = room["id"].asString();
                if (!id) { status("Room creation returned no ID."); return; }
                m_activeRoom = id.unwrap();
                Mod::get()->setSavedValue("gdplus-live-room-id", m_activeRoom);
                if (m_roomId) m_roomId->setString(m_activeRoom.c_str());
                status("Live room created. Room ID copied into the join field.");
                refresh();
                return;
            }
            case LiveRequest::Join: {
                auto url = data["playbackUrl"].asString();
                status(url && !url.unwrap().empty()
                    ? "Joined room. Playback URL is configured; in-mod video playback is not available yet."
                    : "Joined room. Room presence works, but gameplay video transport is not connected yet.");
                refresh();
                return;
            }
            case LiveRequest::End:
                status("Your live room has ended.");
                m_activeRoom.clear();
                Mod::get()->setSavedValue("gdplus-live-room-id", std::string());
                refresh();
                return;
            default: return;
        }
    }
    bool init() override {
        if (!Popup::init(430.f, 360.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+ LIVE");
        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        m_activeRoom = Mod::get()->getSavedValue<std::string>("gdplus-live-room-id", "");
        m_status = CCLabelBMFont::create("Loading GD+ Live...", "chatFont.fnt");
        m_status->setScale(.36f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f, -28.f});
        m_rooms = CCLabelBMFont::create("Loading live rooms...", "chatFont.fnt");
        m_rooms->setScale(.34f);
        m_rooms->setAnchorPoint({0.f, 1.f});
        m_rooms->setAlignment(kCCTextAlignmentLeft);
        m_rooms->setWidth(370.f);
        m_mainLayer->addChildAtPosition(m_rooms, Anchor::Center, {-180.f, 45.f});
        m_title = CCTextInputNode::create(160.f, 22.f, "Stream title", "bigFont.fnt");
        m_playback = CCTextInputNode::create(230.f, 22.f, "HTTPS playback URL (optional)", "bigFont.fnt");
        m_roomId = CCTextInputNode::create(230.f, 22.f, "Room ID", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_title, Anchor::Bottom, {-110.f, 90.f});
        m_mainLayer->addChildAtPosition(m_playback, Anchor::Bottom, {105.f, 90.f});
        m_mainLayer->addChildAtPosition(m_roomId, Anchor::Bottom, {0.f, 58.f});
        auto add = [this](char const* label, auto handler, float x, float y) {
            auto item = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(label, "goldFont.fnt", "GJ_button_01.png", .55f),
                this, handler);
            m_buttonMenu->addChildAtPosition(item, Anchor::Bottom, {x, y});
        };
        add("Refresh", menu_selector(LivePopup::onRefresh), -125.f, 20.f);
        add("Create Live", menu_selector(LivePopup::onCreate), 0.f, 20.f);
        add("Join Room", menu_selector(LivePopup::onJoin), 125.f, 20.f);
        add("End My Live", menu_selector(LivePopup::onEnd), -95.f, -12.f);
        add("Open Viewer", menu_selector(LivePopup::onView), 95.f, -12.f);
        connect();
        return true;
    }
public:
    static LivePopup* create() {
        auto ret = new LivePopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};
}

void showGDPlusLivePopup() {
    if (auto popup = LivePopup::create()) popup->show();
}
