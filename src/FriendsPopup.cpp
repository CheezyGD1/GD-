#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <string>

using namespace geode::prelude;

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
enum class FriendsRequest { None, Session, Me, List, Search, Add, Remove, Accept, Decline };

class FriendsPopup : public Popup {
    EventListener<web::WebTask> m_listener;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_list = nullptr;
    CCTextInputNode* m_friendId = nullptr;
    std::string m_token;
    std::string m_playerId;
    std::string m_firstIncoming;
    FriendsRequest m_request = FriendsRequest::None;
    bool m_pending = false;

    void status(std::string const& value) {
        if (m_status) m_status->setString(value.c_str());
    }

    void send(std::string const& method, std::string const& path, FriendsRequest kind, std::string const& body = {}) {
        if (m_pending) return;
        m_pending = true;
        m_request = kind;
        web::WebRequest request;
        request.header("Accept", "application/json");
        if (!m_token.empty()) request.header("Authorization", "Bearer " + m_token);
        if (method == "GET") {
            m_listener.setFilter(request.get(std::string(API) + path));
        } else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.setFilter(request.send(method, std::string(API) + path));
        }
        status("Connecting...");
    }

    void load() {
        if (m_token.empty()) {
            send("POST", "/v1/session", FriendsRequest::Session, R"({"displayName":"GD+ Player"})");
            return;
        }
        send("GET", "/v1/me", FriendsRequest::Me);
    }

    void onRefresh(CCObject*) { load(); }

    void onAdd(CCObject*) {
        if (!m_friendId) return;
        std::string query = m_friendId->getString();
        if (query.size() == 36) {
            send("POST", "/v1/friends/requests", FriendsRequest::Add,
                fmt::format(R"({{"playerId":"{}"}})", query));
            return;
        }
        if (query.size() < 2) { status("Enter a display name or a GD+ ID."); return; }
        std::string encoded;
        for (char ch : query) {
            if (ch == ' ') encoded += "%20";
            else if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                     (ch >= '0' && ch <= '9') || ch == '-' || ch == '_') encoded += ch;
            else { status("Use letters, numbers, spaces, - or _ for name search."); return; }
        }
        send("GET", "/v1/players/search?q=" + encoded, FriendsRequest::Search);
    }

    void onRemove(CCObject*) {
        if (!m_friendId) return;
        std::string id = m_friendId->getString();
        if (id.size() != 36) { status("Enter the friend's GD+ ID to remove them."); return; }
        send("DELETE", "/v1/friends/" + id, FriendsRequest::Remove);
    }

    void onAccept(CCObject*) {
        if (m_firstIncoming.empty()) { status("No incoming requests to accept."); return; }
        send("POST", "/v1/friends/requests/" + m_firstIncoming + "/accept", FriendsRequest::Accept, "{}");
    }

    void onDecline(CCObject*) {
        if (m_firstIncoming.empty()) { status("No incoming requests to decline."); return; }
        send("POST", "/v1/friends/requests/" + m_firstIncoming + "/decline", FriendsRequest::Decline, "{}");
    }

    void onTask(web::WebTask::Event* event) {
        m_pending = false;
        if (event->isCancelled()) { status("Request cancelled."); return; }
        auto response = event->getValue();
        if (!response) { status("No server response."); return; }
        if (!response->ok()) {
            status(fmt::format("Server error ({})", response->code()));
            return;
        }
        auto parsed = response->json();
        if (!parsed) { status("Couldn't read server response."); return; }
        auto data = parsed.unwrap();

        if (m_request == FriendsRequest::Session) {
            auto token = data["token"].asString();
            if (!token) { status("Couldn't create a GD+ session."); return; }
            m_token = token.unwrap();
            Mod::get()->setSavedValue("gdplus-race-token", m_token);
            load();
            return;
        }
        if (m_request == FriendsRequest::Me) {
            auto player = data["player"];
            auto id = player["id"].asString();
            if (id) m_playerId = id.unwrap();
            send("GET", "/v1/friends", FriendsRequest::List);
            return;
        }
        if (m_request == FriendsRequest::List) {
            auto friends = data["friends"].asArray();
            auto incoming = data["incoming"].asArray();
            m_firstIncoming.clear();
            std::string text = "YOUR GD+ FRIENDS\n";
            if (friends) {
                for (auto const& friendData : friends.unwrap()) {
                    auto name = friendData["name"].asString();
                    auto id = friendData["id"].asString();
                    auto online = friendData["online"].asBool();
                    text += fmt::format("{} {}\n", online && online.unwrap() ? "[ONLINE]" : "[OFFLINE]",
                        name ? name.unwrap() : "Player");
                    if (id) text += fmt::format("  {}\n", id.unwrap());
                }
            }
            if (!friends || friends.unwrap().empty()) text += "No friends added yet.\n";
            text += "\nINCOMING REQUESTS\n";
            if (incoming) {
                for (auto const& request : incoming.unwrap()) {
                    auto id = request["id"].asString();
                    auto name = request["display_name"].asString();
                    if (m_firstIncoming.empty() && id) m_firstIncoming = id.unwrap();
                    text += fmt::format("{}\n", name ? name.unwrap() : "Player");
                }
            }
            if (!incoming || incoming.unwrap().empty()) text += "No pending requests.\n";
            if (m_list) m_list->setString(text.c_str());
            status(fmt::format("{} friend(s), {} incoming request(s).",
                friends ? friends.unwrap().size() : 0, incoming ? incoming.unwrap().size() : 0));
            return;
        }
        if (m_request == FriendsRequest::Search) {
            auto players = data["players"].asArray();
            if (!players || players.unwrap().empty()) { status("No matching player found."); return; }
            auto id = players.unwrap()[0]["id"].asString();
            auto name = players.unwrap()[0]["name"].asString();
            if (!id) { status("Search result did not include a player ID."); return; }
            send("POST", "/v1/friends/requests", FriendsRequest::Add,
                fmt::format(R"({{"playerId":"{}"}})", id.unwrap()));
            status(fmt::format("Sending request to {}...", name ? name.unwrap() : "player"));
            return;
        }
        if (m_request == FriendsRequest::Add) status("Friend request sent. Refresh to see updates.");
        else if (m_request == FriendsRequest::Remove) { status("Friend removed."); load(); }
        else if (m_request == FriendsRequest::Accept) { status("Friend request accepted."); load(); }
        else if (m_request == FriendsRequest::Decline) { status("Friend request declined."); load(); }
    }

    bool init() override {
        if (!Popup::init(360.f, 300.f)) return false;
        setTitle("GD+ FRIENDS");
        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");

        m_status = CCLabelBMFont::create("Loading friends...", "chatFont.fnt");
        m_status->setScale(.42f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f, -38.f});

        m_list = CCLabelBMFont::create("Loading...", "chatFont.fnt");
        m_list->setScale(.36f);
        m_list->setAnchorPoint({0.f, 1.f});
        m_list->setAlignment(kCCTextAlignmentLeft);
        m_list->setDimensions({300.f, 125.f});
        m_mainLayer->addChildAtPosition(m_list, Anchor::Center, {-145.f, 8.f});

        m_friendId = CCTextInputNode::create(250.f, 30.f, "Friend name or GD+ ID", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_friendId, Anchor::Bottom, {0.f, 57.f});

        auto add = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Add Friend", "goldFont.fnt", "GJ_button_01.png", .62f),
            this, menu_selector(FriendsPopup::onAdd));
        auto refresh = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Refresh", "goldFont.fnt", "GJ_button_02.png", .62f),
            this, menu_selector(FriendsPopup::onRefresh));
        auto accept = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Accept", "goldFont.fnt", "GJ_button_01.png", .58f),
            this, menu_selector(FriendsPopup::onAccept));
        auto decline = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Decline", "goldFont.fnt", "GJ_button_06.png", .58f),
            this, menu_selector(FriendsPopup::onDecline));
        auto remove = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Remove", "goldFont.fnt", "GJ_button_06.png", .58f),
            this, menu_selector(FriendsPopup::onRemove));
        m_buttonMenu->addChildAtPosition(add, Anchor::Bottom, {-86.f, 20.f});
        m_buttonMenu->addChildAtPosition(refresh, Anchor::Bottom, {86.f, 20.f});
        m_buttonMenu->addChildAtPosition(accept, Anchor::Bottom, {-62.f, -15.f});
        m_buttonMenu->addChildAtPosition(decline, Anchor::Bottom, {62.f, -15.f});
        m_buttonMenu->addChildAtPosition(remove, Anchor::Bottom, {0.f, -48.f});

        m_listener.bind(this, &FriendsPopup::onTask);
        load();
        return true;
    }

public:
    static FriendsPopup* create() {
        auto ret = new FriendsPopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};
}

void showGDPlusFriendsPopup() {
    if (auto popup = FriendsPopup::create()) popup->show();
}
