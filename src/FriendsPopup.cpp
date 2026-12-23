#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <string>

using namespace geode::prelude;

namespace {
std::string escapeJson(std::string const& value) {
    std::string out;
    for (char c : value) { if (c == '\\' || c == '"') out += '\\'; if (c != '\n' && c != '\r') out += c; }
    return out;
}
constexpr auto API = "https://gdplus-race-api.onrender.com";
enum class FriendsRequest { None, Session, Me, List, Search, Add, Remove, Accept, Decline, Profile, SaveProfile };

class FriendsPopup : public Popup {
    async::TaskHolder<web::WebResponse> m_listener;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_list = nullptr;
    CCTextInputNode* m_friendId = nullptr;
    CCTextInputNode* m_statusMessage = nullptr;
    CCTextInputNode* m_privacy = nullptr;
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
            m_listener.spawn(request.get(std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        } else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.spawn(request.send(method, std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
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

    void onProfile(CCObject*) {
        auto id=m_friendId?std::string(m_friendId->getString()):"";
        if(id.size()!=36){status("Enter a friend's 36-character ID to view their profile.");return;}
        send("GET","/v1/players/"+id+"/profile",FriendsRequest::Profile);
    }
    void onSaveProfile(CCObject*) {
        auto message=m_statusMessage?std::string(m_statusMessage->getString()):"";
        auto visibility=m_privacy?std::string(m_privacy->getString()):"friends";
        if(visibility!="public"&&visibility!="friends"&&visibility!="private"){status("Privacy must be public, friends, or private.");return;}
        send("PATCH","/v1/me/profile",FriendsRequest::SaveProfile,
            fmt::format(R"({{"statusMessage":"{}","visibility":"{}"}})",escapeJson(message),escapeJson(visibility)));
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
        if (!response.ok()) {
            status(fmt::format("Server error ({})", response.code()));
            return;
        }
        auto parsed = response.json();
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
                    auto activity = friendData["activity"].asString();
                    auto message = friendData["statusMessage"].asString();
                    text += fmt::format("{} {} — {}\n", online && online.unwrap() ? "[ONLINE]" : "[OFFLINE]",
                        name ? name.unwrap() : "Player", activity ? activity.unwrap() : "online");
                    if(message && !message.unwrap().empty()) text += "  " + message.unwrap() + "\n";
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
        if(m_request==FriendsRequest::Profile){
            auto profile=data["profile"];
            auto name=profile["display_name"].asString();auto message=profile["status_message"].asString();
            auto activity=profile["activity"].asString();auto visibility=profile["profile_visibility"].asString();
            auto level=profile["current_level_id"].asInt();auto online=profile["online"].asBool();
            std::string details=fmt::format("PROFILE: {}\nSTATUS: {}\nACTIVITY: {}\nPRIVACY: {}\nLEVEL ID: {}",
                name?name.unwrap():"Player",message?message.unwrap():"",activity?activity.unwrap():"online",
                visibility?visibility.unwrap():"friends",level?level.unwrap():0);
            if(m_list)m_list->setString(details.c_str());
            status(online&&online.unwrap()?"Player is online.":"Player is offline.");
            return;
        }
        if(m_request==FriendsRequest::SaveProfile){status("Profile status and privacy saved.");load();return;}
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
        if (!Popup::init(360.f, 345.f)) return false;
        setTitle("GD+ FRIENDS");
        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");

        m_status = CCLabelBMFont::create("Loading friends...", "chatFont.fnt");
        m_status->setScale(.42f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f, -38.f});

        m_list = CCLabelBMFont::create("Loading...", "chatFont.fnt");
        m_list->setScale(.36f);
        m_list->setAnchorPoint({0.f, 1.f});
        m_list->setAlignment(kCCTextAlignmentLeft);
        m_list->setWidth(300.f, 125.f});
        m_mainLayer->addChildAtPosition(m_list, Anchor::Center, {-145.f, 8.f});

        m_friendId = CCTextInputNode::create(250.f, 30.f, "Friend name or GD+ ID", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_friendId, Anchor::Bottom, {0.f, 100.f});
        m_statusMessage = CCTextInputNode::create(220.f, 24.f, "Your status message", "bigFont.fnt");
        m_privacy = CCTextInputNode::create(115.f, 24.f, "public/friends/private", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_statusMessage, Anchor::Bottom, {-100.f, 67.f});
        m_mainLayer->addChildAtPosition(m_privacy, Anchor::Bottom, {115.f, 67.f});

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
        m_buttonMenu->addChildAtPosition(add, Anchor::Bottom, {-86.f, 27.f});
        m_buttonMenu->addChildAtPosition(refresh, Anchor::Bottom, {86.f, 27.f});
        m_buttonMenu->addChildAtPosition(accept, Anchor::Bottom, {-62.f, -8.f});
        m_buttonMenu->addChildAtPosition(decline, Anchor::Bottom, {62.f, -8.f});
        m_buttonMenu->addChildAtPosition(remove, Anchor::Bottom, {-86.f, -43.f});
        auto profile = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Profile", "goldFont.fnt", "GJ_button_02.png", .58f),
            this, menu_selector(FriendsPopup::onProfile));
        auto saveProfile = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Save Profile", "goldFont.fnt", "GJ_button_01.png", .58f),
            this, menu_selector(FriendsPopup::onSaveProfile));
        m_buttonMenu->addChildAtPosition(profile, Anchor::Bottom, {0.f, -43.f});
        m_buttonMenu->addChildAtPosition(saveProfile, Anchor::Bottom, {100.f, -43.f});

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
