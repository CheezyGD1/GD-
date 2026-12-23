#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/cocos/extensions/network/WebSocket.h>
#include <string>

using namespace geode::prelude;

namespace {
constexpr auto API="https://gdplus-race-api.onrender.com";
enum class CollabRequest { None, Session, List, Create, Invite, Details, Operations, History, Chat, Restore, Role, Leave, Close };

class CollabPopup : public Popup, public cocos2d::extension::WebSocket::Delegate {
    EventListener<web::WebTask> m_listener;
    cocos2d::extension::WebSocket* m_socket=nullptr;
    CCLabelBMFont* m_status=nullptr;
    CCLabelBMFont* m_content=nullptr;
    CCTextInputNode* m_name=nullptr;
    CCTextInputNode* m_friend=nullptr;
    CCTextInputNode* m_sessionInput=nullptr;
    CCTextInputNode* m_chatInput=nullptr;
    CCTextInputNode* m_revisionInput=nullptr;
    std::string m_token;
    std::string m_sessionId;
    int m_revision=0;
    CollabRequest m_request=CollabRequest::None;
    bool m_pending=false;

    void status(std::string const& value){if(m_status)m_status->setString(value.c_str());}
    void send(std::string const& method,std::string const& path,CollabRequest kind,std::string const& body={}){
        if(m_pending)return;
        m_pending=true;m_request=kind;
        web::WebRequest request;
        request.header("Accept","application/json");
        if(!m_token.empty())request.header("Authorization","Bearer "+m_token);
        if(method=="GET")m_listener.setFilter(request.get(std::string(API)+path));
        else{request.header("Content-Type","application/json");if(!body.empty())request.bodyString(body);m_listener.setFilter(request.send(method,std::string(API)+path));}
        status("Connecting...");
    }
    void connect(){
        if(m_token.empty())send("POST","/v1/session",CollabRequest::Session,R"({"displayName":"GD+ Player"})");
        else list();
    }
    void connectSocket(){
        if(m_sessionId.empty()||m_token.empty())return;
        if(m_socket){m_socket->close();delete m_socket;m_socket=nullptr;}
        auto url=std::string("wss://gdplus-race-api.onrender.com/?editorSessionId=")+m_sessionId+"&token="+m_token;
        m_socket=new cocos2d::extension::WebSocket();
        if(!m_socket->init(*this,url)){delete m_socket;m_socket=nullptr;status("Realtime sync unavailable; use Sync Log.");}
    }
    void onOpen(cocos2d::extension::WebSocket*) override {status("Realtime editor sync connected.");}
    void onMessage(cocos2d::extension::WebSocket*,cocos2d::extension::WebSocket::Data const& message) override {
        if(!message.bytes||message.len<=0)return;
        auto parsed=matjson::parse(std::string(message.bytes,static_cast<size_t>(message.len)));if(!parsed)return;
        auto data=parsed.unwrap();auto event=data["event"].asString();if(!event)return;
        if(event.unwrap()=="editor.chat"){
            auto payload=data["data"];auto name=payload["name"].asString();auto body=payload["body"].asString();
            status(fmt::format("{}: {}",name?name.unwrap():"Collaborator",body?body.unwrap():""));
            return;
        }
        if(event.unwrap()=="editor.member.left"){status("A collaborator left the room.");return;}
        if(event.unwrap()=="editor.member.role"){status("A collaborator's room permissions changed.");return;}
        if(event.unwrap()!="editor.operation")return;
        auto payload=data["data"];auto revision=payload["revision"].asInt();
        if(revision&&revision.unwrap()>m_revision)m_revision=revision.unwrap();
        status(fmt::format("Live collaboration update received (revision {}).",m_revision));
    }
    void onClose(cocos2d::extension::WebSocket*) override {status("Realtime editor sync disconnected.");}
    void onError(cocos2d::extension::WebSocket*,cocos2d::extension::WebSocket::ErrorCode) override {status("Realtime sync error; Sync Log remains available.");}
    ~CollabPopup() override {if(m_socket){m_socket->close();delete m_socket;m_socket=nullptr;}}
    void list(){send("GET","/v1/editor/sessions",CollabRequest::List);}
    void onRefresh(CCObject*){list();}
    void onCreate(CCObject*){
        auto name=m_name?std::string(m_name->getString()):"";
        if(name.empty())name="GD+ Collab";
        send("POST","/v1/editor/sessions",CollabRequest::Create,fmt::format(R"({{"name":"{}"}})",name));
    }
    void onInvite(CCObject*){
        auto id=m_friend?std::string(m_friend->getString()):"";
        if(m_sessionId.empty()||id.size()!=36){status("Create/select a session and enter a friend's 36-character ID.");return;}
        send("POST","/v1/editor/sessions/"+m_sessionId+"/invites",CollabRequest::Invite,
            fmt::format(R"({{"playerId":"{}"}})",id));
    }
    void onUseSession(CCObject*) {
        auto id=m_sessionInput?std::string(m_sessionInput->getString()):std::string();
        if(id.size()!=36||id[8]!='-'||id[13]!='-'||id[18]!='-'||id[23]!='-'){
            status("Enter a valid 36-character room ID from the list.");
            return;
        }
        m_sessionId=id;
        m_revision=0;
        Mod::get()->setSavedValue("gdplus-editor-session-id",m_sessionId);
        connectSocket();
        status("Room selected. Open a level in the editor to sync it.");
    }
    void onDetails(CCObject*){
        if(m_sessionId.empty()){status("Create or refresh to select a collaboration.");return;}
        send("GET","/v1/editor/sessions/"+m_sessionId,CollabRequest::Details);
    }
    void onSync(CCObject*){
        if(m_sessionId.empty()){status("Select a collaboration first.");return;}
        send("GET","/v1/editor/sessions/"+m_sessionId+"/operations?after="+std::to_string(m_revision),CollabRequest::Operations);
    }
    void onHistory(CCObject*) {
        if(m_sessionId.empty()){status("Select a collaboration first.");return;}
        send("GET","/v1/editor/sessions/"+m_sessionId+"/history",CollabRequest::History);
    }
    void onChat(CCObject*) {
        if(m_sessionId.empty()){status("Select a collaboration first.");return;}
        auto body=m_chatInput?std::string(m_chatInput->getString()):std::string();
        if(body.empty()){status("Write a message first.");return;}
        std::string escaped;
        for(char ch:body){if(ch=='"'||ch=='\\')escaped+='\\';if(ch=='\n'||ch=='\r')continue;escaped+=ch;}
        send("POST","/v1/editor/sessions/"+m_sessionId+"/chat",CollabRequest::Chat,
            fmt::format(R"({{"body":"{}"}})",escaped));
    }
    void onClose(CCObject*){
        if(m_sessionId.empty()){status("Select a collaboration first.");return;}
        send("POST","/v1/editor/sessions/"+m_sessionId+"/close",CollabRequest::Close,"{}");
    }
    void onTask(web::WebTask::Event* event){
        m_pending=false;
        if(event->isCancelled()){status("Request cancelled.");return;}
        auto response=event->getValue();
        if(!response){status("No server response.");return;}
        if(!response->ok()){status(fmt::format("Collab service error ({})",response->code()));return;}
        auto parsed=response->json();
        if(!parsed){status("Couldn't read collaboration response.");return;}
        auto data=parsed.unwrap();
        switch(m_request){
            case CollabRequest::Session:{
                auto token=data["token"].asString();
                if(!token){status("Could not create GD+ session.");return;}
                m_token=token.unwrap();Mod::get()->setSavedValue("gdplus-race-token",m_token);list();return;
            }
            case CollabRequest::List:{
                auto sessions=data["sessions"].asArray();
                std::string output="YOUR COLLABORATIONS\n\n";
                if(sessions)for(auto const& session:sessions.unwrap()){
                    auto id=session["id"].asString();auto name=session["name"].asString();
                    auto role=session["role"].asString();auto revision=session["revision"].asInt();
                    if(m_sessionId.empty()&&id){m_sessionId=id.unwrap();Mod::get()->setSavedValue("gdplus-editor-session-id",m_sessionId);}
                    output+=fmt::format("{} [{}] — revision {}\nID: {}\n\n",
                        name?name.unwrap():"Untitled",role?role.unwrap():"member",
                        revision?revision.unwrap():0,id?id.unwrap():"");
                }
                if(!sessions||sessions.unwrap().empty())output+="No open collaboration rooms yet. Create one and invite a friend.\n";
                if(m_content)m_content->setString(output.c_str());
                status(fmt::format("{} collaboration room(s).",sessions?sessions.unwrap().size():0));return;
            }
            case CollabRequest::Create:{
                auto session=data["session"];auto id=session["id"].asString();
                if(id){m_sessionId=id.unwrap();Mod::get()->setSavedValue("gdplus-editor-session-id",m_sessionId);}
                m_revision=0;status("Collaboration created. Invite a friend by GD+ ID.");connectSocket();list();return;
            }
            case CollabRequest::Invite:status("Friend added as an editor.");onDetails(nullptr);return;
            case CollabRequest::Details:{
                auto session=data["session"];auto name=session["name"].asString();auto revision=session["revision"].asInt();
                if(revision)m_revision=revision.unwrap();
                connectSocket();
                auto members=data["members"].asArray();
                std::string output=fmt::format("SESSION: {}\nREVISION: {}\n\nMEMBERS\n",
                    name?name.unwrap():"Collaboration",m_revision);
                if(members)for(auto const& member:members.unwrap()){
                    auto memberName=member["name"].asString();auto role=member["role"].asString();auto online=member["online"].asBool();
                    output+=fmt::format("{} {} [{}]\n",online&&online.unwrap()?"[ONLINE]":"[OFFLINE]",
                        memberName?memberName.unwrap():"Player",role?role.unwrap():"viewer");
                }
                if(m_content)m_content->setString(output.c_str());
                status("Session details loaded. Editor operation sync is available through the service.");return;
            }
            case CollabRequest::History:{
                auto history=data["history"].asArray();std::string output="COLLABORATION HISTORY\n\n";
                if(history)for(auto const& item:history.unwrap()){
                    auto revision=item["revision"].asInt();auto author=item["author"].asString();
                    auto operation=item["operation"];auto type=operation["type"].asString();
                    output+=fmt::format("Revision {} — {} ({})\n",revision?revision.unwrap():0,
                        author?author.unwrap():"Player",type?type.unwrap():"change");
                }
                if(!history||history.unwrap().empty())output+="No saved revisions yet.\n";
                if(m_content)m_content->setString(output.c_str());status("History loaded.");return;
            }
            case CollabRequest::Role:{status("Collaborator permissions updated.");return;}
            case CollabRequest::Leave:{
                m_sessionId.clear();m_revision=0;
                Mod::get()->setSavedValue<std::string>("gdplus-editor-session-id","");
                status("You left the collaboration.");
                if(m_socket){m_socket->close();delete m_socket;m_socket=nullptr;}
                list();return;
            }
            case CollabRequest::Restore:{
                auto revision=data["revision"].asInt();
                if(revision)m_revision=revision.unwrap();
                status(fmt::format("Revision restored as new revision {}.",m_revision));return;
            }
            case CollabRequest::Chat:{if(m_chatInput)m_chatInput->setString("");status("Message sent to collaboration chat.");return;}
            case CollabRequest::Operations:{
                auto operations=data["operations"].asArray();int count=0;
                if(operations)for(auto const& operation:operations.unwrap()){
                    auto revision=operation["revision"].asInt();if(revision&&revision.unwrap()>m_revision)m_revision=revision.unwrap();++count;
                }
                status(fmt::format("{} collaboration operation(s) received. Latest revision {}.",count,m_revision));return;
            }
            case CollabRequest::Close:status("Collaboration closed.");m_sessionId.clear();Mod::get()->setSavedValue<std::string>("gdplus-editor-session-id","");list();return;
            default:return;
        }
    }
    bool init() override{
        if(!Popup::init(420.f,340.f))return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+ EDITOR COLLAB");
        m_token=Mod::get()->getSavedValue<std::string>("gdplus-race-token","");
        m_status=CCLabelBMFont::create("Loading collaborations...","chatFont.fnt");
        m_status->setScale(.38f);m_mainLayer->addChildAtPosition(m_status,Anchor::Top,{0.f,-30.f});
        m_content=CCLabelBMFont::create("Loading...","chatFont.fnt");
        m_content->setScale(.34f);m_content->setAnchorPoint({0.f,1.f});m_content->setAlignment(kCCTextAlignmentLeft);
        m_content->setDimensions({370.f,145.f});m_mainLayer->addChildAtPosition(m_content,Anchor::Center,{-178.f,25.f});
        m_name=CCTextInputNode::create(155.f,22.f,"Session name","bigFont.fnt");
        m_friend=CCTextInputNode::create(190.f,22.f,"Friend GD+ ID","bigFont.fnt");
        m_sessionInput=CCTextInputNode::create(220.f,22.f,"Room ID from list","bigFont.fnt");
        m_chatInput=CCTextInputNode::create(240.f,22.f,"Collaboration chat message","bigFont.fnt");
        m_revisionInput=CCTextInputNode::create(90.f,22.f,"Revision #","bigFont.fnt");
        auto savedRoom=Mod::get()->getSavedValue<std::string>("gdplus-editor-session-id","");
        if(!savedRoom.empty())m_sessionInput->setString(savedRoom.c_str());
        m_mainLayer->addChildAtPosition(m_name,Anchor::Bottom,{-112.f,82.f});
        m_mainLayer->addChildAtPosition(m_friend,Anchor::Bottom,{105.f,82.f});
        m_mainLayer->addChildAtPosition(m_sessionInput,Anchor::Bottom,{0.f,112.f});
        m_mainLayer->addChildAtPosition(m_chatInput,Anchor::Bottom,{0.f,85.f});
        m_mainLayer->addChildAtPosition(m_revisionInput,Anchor::Bottom,{125.f,85.f});
        auto add=[this](char const* label,auto handler,float x,float y){
            auto item=CCMenuItemSpriteExtra::create(ButtonSprite::create(label,"goldFont.fnt","GJ_button_01.png",.5f),this,handler);
            m_buttonMenu->addChildAtPosition(item,Anchor::Bottom,{x,y});
        };
        add("Use Room",menu_selector(CollabPopup::onUseSession),0.f,62.f);
        add("Send Chat",menu_selector(CollabPopup::onChat),-125.f,4.f);
        add("History",menu_selector(CollabPopup::onHistory),0.f,4.f);
        add("Restore",menu_selector(CollabPopup::onRestore),125.f,4.f);
        add("Viewer",menu_selector(CollabPopup::onMakeViewer),-145.f,-24.f);
        add("Editor",menu_selector(CollabPopup::onMakeEditor),-48.f,-24.f);
        add("Leave",menu_selector(CollabPopup::onLeave),48.f,-24.f);
        add("Refresh",menu_selector(CollabPopup::onRefresh),-145.f,35.f);
        add("Create",menu_selector(CollabPopup::onCreate),-48.f,35.f);
        add("Details",menu_selector(CollabPopup::onDetails),48.f,35.f);
        add("Invite",menu_selector(CollabPopup::onInvite),145.f,35.f);
        add("Sync Log",menu_selector(CollabPopup::onSync),-80.f,4.f);
        add("Close Room",menu_selector(CollabPopup::onClose),80.f,4.f);
        m_listener.bind(this,&CollabPopup::onTask);
        connect();return true;
    }
public:
    static CollabPopup* create(){auto ret=new CollabPopup();if(ret&&ret->init()){ret->autorelease();return ret;}CC_SAFE_DELETE(ret);return nullptr;}
};
}
void showGDPlusCollabPopup(){if(auto popup=CollabPopup::create())popup->show();}
