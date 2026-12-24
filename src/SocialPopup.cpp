#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
#include <Geode/cocos/extensions/network/WebSocket.h>
#endif
#include <string>
#include <vector>

using namespace geode::prelude;

#if defined(GEODE_IS_IOS)
class PartySocketDelegate {};
#else
using PartySocketDelegate = cocos2d::extension::WebSocket::Delegate;
#endif

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
enum class SocialRequest { None, Session, Me, Parties, Invites, Notifications, CreateParty, AcceptInvite, DeclineInvite, LeaveParty, InviteFriend, Messages, PartyMembers, SendMessage, ReadNotification, PromoteMember, DemoteMember, KickMember };

std::string jsonEscape(std::string value) {
    std::string out;
    for (char c : value) {
        if (c == '\\' || c == '"') out += '\\';
        if (c == '\n' || c == '\r') continue;
        out += c;
    }
    return out;
}

class SocialPopup : public Popup, public PartySocketDelegate {
    async::TaskHolder<web::WebResponse> m_listener;
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
    cocos2d::extension::WebSocket* m_socket = nullptr;
#endif
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_content = nullptr;
    CCTextInputNode* m_partyName = nullptr;
    CCTextInputNode* m_playerId = nullptr;
    CCTextInputNode* m_chatInput = nullptr;
    std::string m_token;
    std::string m_partyId;
    std::string m_firstInvite;
    std::string m_firstUnread;
    std::string m_firstParty;
    std::string m_summary;
    SocialRequest m_request = SocialRequest::None;
    bool m_pending = false;

    void status(std::string const& value) { if (m_status) m_status->setString(value.c_str()); }
    void send(std::string const& method, std::string const& path, SocialRequest kind, std::string const& body = {}) {
        if (m_pending) return;
        m_pending = true;
        m_request = kind;
        web::WebRequest request;
        request.header("Accept", "application/json");
        if (!m_token.empty()) request.header("Authorization", "Bearer " + m_token);
        if (method == "GET") m_listener.spawn(request.get(std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.spawn(request.send(method, std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        }
        status("Connecting...");
    }
    void refresh() {
        if (m_token.empty()) {
            send("POST", "/v1/session", SocialRequest::Session, R"({"displayName":"GD+ Player"})");
            return;
        }
        send("GET", "/v1/me", SocialRequest::Me);
    }
    void loadParties() { send("GET", "/v1/parties/me", SocialRequest::Parties); }
    void loadInvites() { send("GET", "/v1/party-invites", SocialRequest::Invites); }
    void loadNotifications() { send("GET", "/v1/notifications", SocialRequest::Notifications); }
    void connectPartySocket() {
#if defined(GEODE_IS_IOS)
        status("Party connected. Live chat updates are unavailable on this iOS SDK; chat refresh remains active.");
#else
        if (m_partyId.empty() || m_token.empty()) return;
        if (m_socket) { m_socket->close(); delete m_socket; m_socket = nullptr; }
        auto url = std::string("wss://gdplus-race-api.onrender.com/?partyId=") + m_partyId + "&token=" + m_token;
        m_socket = new cocos2d::extension::WebSocket();
        if (!m_socket->init(*this, url)) {
            delete m_socket;
            m_socket = nullptr;
            status("Realtime chat unavailable; manual refresh still works.");
        }
#endif
    }
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
    void onOpen(cocos2d::extension::WebSocket*) override { status("Party realtime connection ready."); }
    void onMessage(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::Data const& message) override {
        if (!message.bytes || message.len <= 0) return;
        auto parsed = matjson::parse(std::string(message.bytes, static_cast<size_t>(message.len)));
        if (!parsed) return;
        auto data = parsed.unwrap();
        auto event = data["event"].asString();
        if (!event || event.unwrap() != "party.message") return;
        auto payload = data["data"];
        auto body = payload["body"].asString();
        if (!body) return;
        auto name = payload["name"].asString();
        m_summary += fmt::format("\n{}: {}", name ? name.unwrap() : "Party member", body.unwrap());
        if (m_content) m_content->setString(m_summary.c_str());
    }
    void onClose(cocos2d::extension::WebSocket*) override { status("Party realtime connection closed."); }
    void onError(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::ErrorCode) override {
        status("Party realtime connection error; chat refresh remains available.");
    }
#endif
    ~SocialPopup() override {
#if !defined(GEODE_IS_IOS) && !defined(GDPLUS_NO_WEBSOCKETS)
        if (m_socket) { m_socket->close(); delete m_socket; m_socket = nullptr; }
#endif
    }
    void loadMembers() {
        if (m_partyId.empty()) { status("Create or join a party first."); return; }
        send("GET", "/v1/parties/" + m_partyId + "/members", SocialRequest::PartyMembers);
    }
    void loadMessages() {
        if (m_partyId.empty()) { status("Create or join a party to open chat."); return; }
        send("GET", "/v1/parties/" + m_partyId + "/messages", SocialRequest::Messages);
    }
    void onRefresh(CCObject*) { refresh(); }
    void onCreate(CCObject*) {
        auto name = m_partyName ? std::string(m_partyName->getString()) : "";
        if (name.empty()) name = "GD+ Party";
        send("POST", "/v1/parties", SocialRequest::CreateParty, "{\"name\":\"" + jsonEscape(name) + "\"}");
    }
    void onAccept(CCObject*) {
        if (m_firstInvite.empty()) { status("No pending party invites."); return; }
        send("POST", "/v1/party-invites/" + m_firstInvite + "/accept", SocialRequest::AcceptInvite, "{}");
    }
    void onDecline(CCObject*) {
        if (m_firstInvite.empty()) { status("No pending party invites."); return; }
        send("POST", "/v1/party-invites/" + m_firstInvite + "/decline", SocialRequest::DeclineInvite, "{}");
    }
    void onInvite(CCObject*) {
        auto id = m_playerId ? std::string(m_playerId->getString()) : "";
        if (m_partyId.empty()) { status("Select a party first."); return; }
        if (id.size() != 36) { status("Enter a friend's 36-character GD+ ID."); return; }
        send("POST", "/v1/parties/" + m_partyId + "/invites", SocialRequest::InviteFriend,
             "{\"playerId\":\"" + jsonEscape(id) + "\"}");
    }
    void onPromote(CCObject*) {
        auto id=m_playerId ? std::string(m_playerId->getString()) : "";
        if(m_partyId.empty() || id.size()!=36){status("Select a party and enter a member ID.");return;}
        send("PATCH","/v1/parties/"+m_partyId+"/members/"+id+"/role",SocialRequest::PromoteMember,R"({"role":"moderator"})");
    }
    void onDemote(CCObject*) {
        auto id=m_playerId ? std::string(m_playerId->getString()) : "";
        if(m_partyId.empty() || id.size()!=36){status("Select a party and enter a member ID.");return;}
        send("PATCH","/v1/parties/"+m_partyId+"/members/"+id+"/role",SocialRequest::DemoteMember,R"({"role":"member"})");
    }
    void onKick(CCObject*) {
        auto id=m_playerId ? std::string(m_playerId->getString()) : "";
        if(m_partyId.empty() || id.size()!=36){status("Select a party and enter a member ID.");return;}
        send("DELETE","/v1/parties/"+m_partyId+"/members/"+id,SocialRequest::KickMember);
    }
    void onLeave(CCObject*) {
        if (m_partyId.empty()) { status("No party selected."); return; }
        send("POST", "/v1/parties/" + m_partyId + "/leave", SocialRequest::LeaveParty, "{}");
    }
    void onLoadChat(CCObject*) { loadMessages(); }
    void onMembers(CCObject*) { loadMembers(); }
    void onChat(CCObject*) {
        auto body = m_chatInput ? std::string(m_chatInput->getString()) : "";
        if (m_partyId.empty()) { status("Select a party first."); return; }
        if (body.empty()) { status("Type a message first."); return; }
        send("POST", "/v1/parties/" + m_partyId + "/messages", SocialRequest::SendMessage,
             "{\"body\":\"" + jsonEscape(body) + "\"}");
    }
    void onChatPoll(float) { if (!m_pending && !m_partyId.empty()) loadMessages(); }
    void onRead(CCObject*) {
        if (m_firstUnread.empty()) { status("No unread notifications."); return; }
        send("PATCH", "/v1/notifications/" + m_firstUnread + "/read", SocialRequest::ReadNotification);
    }
    void onTask(web::WebResponse response) {
        m_pending = false;
        if (!response.ok()) { status(fmt::format("Server error ({})", response.code())); return; }
        auto parsed = response.json();
        if (!parsed) { status("Couldn't read server response."); return; }
        auto data = parsed.unwrap();
        switch (m_request) {
            case SocialRequest::Session: {
                auto token = data["token"].asString();
                if (!token) { status("Could not create GD+ session."); return; }
                m_token = token.unwrap();
                Mod::get()->setSavedValue("gdplus-race-token", m_token);
                refresh();
                return;
            }
            case SocialRequest::Me: loadParties(); return;
            case SocialRequest::Parties: {
                auto parties = data["parties"].asArray();
                m_firstParty.clear();
                m_summary = "YOUR PARTIES\n";
                std::string& text = m_summary;
                if (parties) for (auto const& p : parties.unwrap()) {
                    auto id=p["id"].asString(); auto name=p["name"].asString();
                    auto role=p["role"].asString(); auto count=p["member_count"].asInt();
                    if (m_firstParty.empty() && id) m_firstParty=id.unwrap();
                    text += fmt::format("{}  ({}/8) [{}]\n", name ? name.unwrap() : "Party",
                        count ? count.unwrap() : 1, role ? role.unwrap() : "member");
                }
                if (!parties || parties.unwrap().empty()) text += "No party yet. Create one or accept an invite.\n";
                if (m_partyId.empty()) m_partyId = m_firstParty;
                if (!m_partyId.empty()) connectPartySocket();
                if (m_content) m_content->setString(text.c_str());
                loadInvites();
                return;
            }
            case SocialRequest::Invites: {
                auto invites=data["invites"].asArray();
                m_firstInvite.clear();
                m_summary += "\nPENDING INVITES\n";
                std::string& text = m_summary;
                if (invites) for (auto const& invite : invites.unwrap()) {
                    auto id=invite["id"].asString(); auto name=invite["name"].asString();
                    auto sender=invite["sender_name"].asString();
                    if (m_firstInvite.empty() && id) m_firstInvite=id.unwrap();
                    text += fmt::format("{} — from {}\n", name ? name.unwrap() : "Party",
                        sender ? sender.unwrap() : "Player");
                }
                if (!invites || invites.unwrap().empty()) text += "No pending invites.\n";
                if (m_content) m_content->setString(text.c_str());
                loadNotifications();
                return;
            }
            case SocialRequest::Notifications: {
                auto notes=data["notifications"].asArray();
                m_firstUnread.clear();
                m_summary += "\nNOTIFICATIONS\n";
                std::string& text = m_summary;
                if (notes) for (auto const& note : notes.unwrap()) {
                    auto id=note["id"].asString(); auto title=note["title"].asString();
                    auto body=note["body"].asString(); bool unread=note["read_at"].isNull();
                    if (m_firstUnread.empty() && id && unread) m_firstUnread=id.unwrap();
                    text += fmt::format("{} {}\n", unread ? "[NEW]" : "[READ]",
                        title ? title.unwrap() : "Notification");
                    if (body && !body.unwrap().empty()) text += "  " + body.unwrap() + "\n";
                }
                if (!notes || notes.unwrap().empty()) text += "No notifications.\n";
                if (m_content) m_content->setString(text.c_str());
                status(fmt::format("{} notification(s). Party selected: {}",
                    notes ? notes.unwrap().size() : 0, m_partyId.empty() ? "none" : m_partyId.substr(0,8)));
                return;
            }
            case SocialRequest::CreateParty: {
                auto party=data["party"]; auto id=party["id"].asString();
                if (id) m_partyId=id.unwrap();
                status("Party created. Refresh to update the list.");
                loadParties(); return;
            }
            case SocialRequest::AcceptInvite: status("Joined party."); m_partyId.clear(); loadParties(); return;
            case SocialRequest::DeclineInvite: status("Invite declined."); loadParties(); return;
            case SocialRequest::LeaveParty: status("Left party."); m_partyId.clear(); loadParties(); return;
            case SocialRequest::InviteFriend: status("Party invitation sent."); loadParties(); return;
            case SocialRequest::PromoteMember: status("Member promoted to moderator."); loadMembers(); return;
            case SocialRequest::DemoteMember: status("Moderator changed to member."); loadMembers(); return;
            case SocialRequest::KickMember: status("Member removed from party."); loadMembers(); return;
            case SocialRequest::PartyMembers: {
                auto members=data["members"].asArray();
                std::string text="PARTY MEMBERS\n";
                if (members) for (auto const& member : members.unwrap()) {
                    auto name=member["name"].asString(); auto role=member["role"].asString();
                    auto online=member["online"].asBool();
                    text += fmt::format("{} {} [{}]\n", online && online.unwrap() ? "[ONLINE]" : "[OFFLINE]",
                        name ? name.unwrap() : "Player", role ? role.unwrap() : "member");
                }
                if (!members || members.unwrap().empty()) text += "No party members found.\n";
                if (m_content) m_content->setString(text.c_str());
                status(fmt::format("{} party member(s).", members ? members.unwrap().size() : 0));
                return;
            }
            case SocialRequest::Messages: {
                auto messages=data["messages"].asArray();
                std::string text="PARTY CHAT (latest 50)\n";
                if (messages) for (auto const& msg : messages.unwrap()) {
                    auto name=msg["name"].asString(); auto body=msg["body"].asString();
                    text += fmt::format("{}: {}\n", name ? name.unwrap() : "Player", body ? body.unwrap() : "");
                }
                if (m_content) m_content->setString(text.c_str());
                status("Chat refreshed.");
                return;
            }
            case SocialRequest::SendMessage: status("Message sent."); loadMessages(); return;
            case SocialRequest::ReadNotification: status("Notification marked read."); loadNotifications(); return;
            default: return;
        }
    }
    bool init() override {
        if (!Popup::init(420.f, 340.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+ SOCIAL");
        m_token=Mod::get()->getSavedValue<std::string>("gdplus-race-token","");
        m_status=CCLabelBMFont::create("Loading social...", "chatFont.fnt");
        m_status->setScale(.39f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f,-34.f});
        m_content=CCLabelBMFont::create("Loading...", "chatFont.fnt");
        m_content->setScale(.34f);
        m_content->setAnchorPoint({0.f,1.f});
        m_content->setAlignment(kCCTextAlignmentLeft);
        m_content->setWidth(370.f);
        m_mainLayer->addChildAtPosition(m_content, Anchor::Center, {-178.f,22.f});
        m_partyName=CCTextInputNode::create(125.f,22.f,"Party name","bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_partyName,Anchor::Bottom,{-133.f,82.f});
        m_playerId=CCTextInputNode::create(180.f,22.f,"Friend GD+ ID","bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_playerId,Anchor::Bottom,{91.f,82.f});
        m_chatInput=CCTextInputNode::create(235.f,22.f,"Party message","bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_chatInput,Anchor::Bottom,{-85.f,47.f});
        auto add=[this](char const* label, auto handler, float x, float y) {
            auto item=CCMenuItemSpriteExtra::create(ButtonSprite::create(label,"goldFont.fnt","GJ_button_01.png",.52f),this,handler);
            m_buttonMenu->addChildAtPosition(item,Anchor::Bottom,{x,y});
        };
        add("Refresh",menu_selector(SocialPopup::onRefresh),-145.f,12.f);
        add("Create",menu_selector(SocialPopup::onCreate),-45.f,12.f);
        add("Accept",menu_selector(SocialPopup::onAccept),55.f,12.f);
        add("Decline",menu_selector(SocialPopup::onDecline),145.f,12.f);
        add("Invite",menu_selector(SocialPopup::onInvite),-145.f,-22.f);
        add("Leave",menu_selector(SocialPopup::onLeave),-48.f,-22.f);
        add("Chat",menu_selector(SocialPopup::onChat),48.f,-22.f);
        add("Load Chat",menu_selector(SocialPopup::onLoadChat),145.f,-22.f);
        add("Promote",menu_selector(SocialPopup::onPromote),-145.f,-53.f);
        add("Demote",menu_selector(SocialPopup::onDemote),-48.f,-53.f);
        add("Kick",menu_selector(SocialPopup::onKick),48.f,-53.f);
        add("Members",menu_selector(SocialPopup::onMembers),145.f,-53.f);
        add("Read New",menu_selector(SocialPopup::onRead),0.f,-82.f);
        refresh();
        this->schedule(schedule_selector(SocialPopup::onChatPoll), 5.f);
        return true;
    }
public:
    static SocialPopup* create() {
        auto ret=new SocialPopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret); return nullptr;
    }
};
}

void showGDPlusSocialPopup() { if (auto popup=SocialPopup::create()) popup->show(); }
