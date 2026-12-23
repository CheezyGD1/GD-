#include <Geode/Geode.hpp>
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/cocos/extensions/network/WebSocket.h>
#include <algorithm>
#include <chrono>
#include <optional>
#include <unordered_map>
#include <unordered_set>

using namespace geode::prelude;

namespace {
constexpr char const* kAPI = "https://gdplus-race-api.onrender.com";

std::string jsonEscape(std::string const& value) {
    std::string out;
    out.reserve(value.size() + 16);
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    constexpr char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out += hex[(ch >> 4) & 0xf];
                    out += hex[ch & 0xf];
                } else out += static_cast<char>(ch);
        }
    }
    return out;
}

std::vector<std::string> splitObjects(std::string const& snapshot) {
    std::vector<std::string> objects;
    size_t start=0;
    while(start<snapshot.size()){
        auto end=snapshot.find(';',start);
        if(end==std::string::npos)end=snapshot.size();
        if(end>start)objects.push_back(snapshot.substr(start,end-start));
        start=end+1;
    }
    return objects;
}

std::string mergeSnapshots(std::string const& base,std::string const& local,std::string const& remote) {
    auto baseObjects=splitObjects(base);
    auto localObjects=splitObjects(local);
    auto remoteObjects=splitObjects(remote);
    std::unordered_set<std::string> baseSet(baseObjects.begin(),baseObjects.end());
    std::unordered_set<std::string> localSet(localObjects.begin(),localObjects.end());
    std::unordered_set<std::string> remoteSet(remoteObjects.begin(),remoteObjects.end());
    std::unordered_set<std::string> added;
    std::string merged;
    auto append=[&](std::string const& object){
        if(added.insert(object).second){merged+=object;merged+=';';}
    };
    // Existing objects survive only if neither collaborator deleted them.
    for(auto const& object:remoteObjects){
        if(!baseSet.contains(object)||localSet.contains(object))append(object);
    }
    // Preserve additions made locally while the remote snapshot was in flight.
    for(auto const& object:localObjects){
        if(!baseSet.contains(object))append(object);
    }
    return merged;
}

class EditorSyncNode : public CCNode, public cocos2d::extension::WebSocket::Delegate {
    EditorUI* m_ui = nullptr;
    cocos2d::extension::WebSocket* m_socket = nullptr;
    EventListener<web::WebTask> m_listener;
    std::string m_token, m_session, m_lastSnapshot, m_pendingSnapshot;
    int m_revision = 0;
    bool m_pending = false;
    bool m_ready = false;
    std::unordered_map<std::string, CCLabelBMFont*> m_remoteCursors;
    std::unordered_map<std::string, std::vector<CCLabelBMFont*>> m_remoteSelections;
    std::chrono::steady_clock::time_point m_lastCursorSent{};
    std::chrono::steady_clock::time_point m_lastSelectionSent{};
    std::chrono::steady_clock::time_point m_lastReconnectAttempt{};
    enum class Request { None, Snapshot, Post } m_request = Request::None;

    std::optional<std::string> capture() const {
        if (!m_ui || !m_ui->m_editorLayer) return std::nullopt;
        auto layer = m_ui->m_editorLayer;
        std::string result;
        for (auto object : layer->m_objectVector) {
            if (!object) continue;
            result += object->getSaveString(layer);
            result += ';';
            if (result.size() > 1700000) return std::nullopt;
        }
        return result;
    }

    void requestSnapshot() {
        if (m_pending || m_session.empty() || m_token.empty()) return;
        m_pending = true;
        m_request = Request::Snapshot;
        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + m_token);
        m_listener.setFilter(request.get(std::string(kAPI) + "/v1/editor/sessions/" + m_session + "/snapshot"));
    }

    void postSnapshot(std::string const& snapshot) {
        if (m_pending || !m_ready) return;
        m_pending = true;
        m_request = Request::Post;
        m_pendingSnapshot = snapshot;
        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Content-Type", "application/json");
        request.header("Authorization", "Bearer " + m_token);
        auto body = std::string("{\"baseRevision\":") + std::to_string(m_revision)
            + ",\"operation\":{\"type\":\"snapshot\",\"objects\":\""
            + jsonEscape(snapshot) + "\"}}";
        request.bodyString(body);
        m_listener.setFilter(request.send("POST",
            std::string(kAPI) + "/v1/editor/sessions/" + m_session + "/operations"
        ));
    }

    void applySnapshot(std::string const& snapshot, int revision) {
        if (!m_ui || !m_ui->m_editorLayer) return;
        if (snapshot == m_pendingSnapshot || snapshot == m_lastSnapshot) {
            m_revision = std::max(m_revision, revision);
            return;
        }
        auto layer = m_ui->m_editorLayer;
        // Applying a peer snapshot is a single replacement transaction. No-undo
        // prevents remote changes from polluting the local editor undo stack.
        layer->removeAllObjects();
        auto created = snapshot.empty() ? nullptr : layer->createObjectsFromString(snapshot, true, true);
        if (!created && !snapshot.empty()) {
            log::warn("GD+ editor sync could not apply a received object snapshot.");
            return;
        }
        m_lastSnapshot = snapshot;
        m_revision = std::max(m_revision, revision);
    }

    void receiveCursor(matjson::Value const& payload) {
        auto id=payload["playerId"].asString();
        auto name=payload["name"].asString();
        auto x=payload["x"].asDouble();
        auto y=payload["y"].asDouble();
        if(!id||!x||!y||!m_ui)return;
        auto key=id.unwrap();
        auto it=m_remoteCursors.find(key);
        if(it==m_remoteCursors.end()){
            auto label=CCLabelBMFont::create(fmt::format("◆ {}",name?name.unwrap():"Collaborator").c_str(),"chatFont.fnt");
            if(!label)return;
            label->setScale(.42f);
            label->setAnchorPoint({0.f,0.f});
            m_ui->addChild(label,999);
            it=m_remoteCursors.emplace(key,label).first;
        }
        it->second->setPosition(m_ui->convertToNodeSpace({static_cast<float>(x.unwrap()),static_cast<float>(y.unwrap())}));
    }

    void receiveSelection(matjson::Value const& payload) {
        auto id=payload["playerId"].asString();
        auto name=payload["name"].asString();
        auto ids=payload["objectIds"].asArray();
        if(!id||!ids||!m_ui||!m_ui->m_editorLayer)return;
        auto key=id.unwrap();
        auto previous=m_remoteSelections.find(key);
        if(previous!=m_remoteSelections.end()){
            for(auto label:previous->second)if(label)label->removeFromParent();
            previous->second.clear();
        }
        auto& labels=m_remoteSelections[key];
        auto layer=m_ui->m_editorLayer;
        for(auto const& rawId:ids.unwrap()){
            auto textId=rawId.asString();
            if(!textId)continue;
            int uniqueId=0;
            try{uniqueId=std::stoi(textId.unwrap());}catch(...){continue;}
            for(auto object:layer->m_objectVector){
                if(!object||object->m_uniqueID!=uniqueId)continue;
                auto label=CCLabelBMFont::create(fmt::format("◆ {}",name?name.unwrap():"Editor").c_str(),"chatFont.fnt");
                if(!label)break;
                label->setScale(.34f);
                label->setAnchorPoint({0.5f,0.f});
                auto world=layer->m_objectLayer->convertToWorldSpace(object->getPosition());
                label->setPosition(m_ui->convertToNodeSpace(world)+CCPoint{0.f,10.f});
                m_ui->addChild(label,998);
                labels.push_back(label);
                break;
            }
        }
    }

    void connectSocket() {
        if(m_session.empty()||m_token.empty())return;
        if(m_socket){
            auto state=m_socket->getReadyState();
            if(state==cocos2d::extension::WebSocket::State::OPEN||state==cocos2d::extension::WebSocket::State::CONNECTING)return;
            delete m_socket;
            m_socket=nullptr;
        }
        m_socket=new cocos2d::extension::WebSocket();
        auto url=std::string("wss://gdplus-race-api.onrender.com/?editorSessionId=")+m_session+"&token="+m_token;
        if(!m_socket->init(*this,url)){
            delete m_socket;m_socket=nullptr;
            log::warn("GD+ editor collaboration reconnect failed.");
        }
    }

    void handleRemoteSnapshot(std::string const& snapshot,int revision) {
        if(snapshot==m_pendingSnapshot||snapshot==m_lastSnapshot){
            m_revision=std::max(m_revision,revision);
            return;
        }
        auto current=capture();
        if(m_ready&&current&&*current!=m_lastSnapshot&&*current!=m_pendingSnapshot){
            auto merged=mergeSnapshots(m_lastSnapshot,*current,snapshot);
            m_revision=std::max(m_revision,revision);
            applySnapshot(merged,revision);
            m_lastSnapshot=snapshot;
            if(merged!=snapshot)postSnapshot(merged);
            else m_lastSnapshot=merged;
            log::info("GD+ merged simultaneous editor changes at revision {}.",revision);
            return;
        }
        applySnapshot(snapshot,revision);
    }

    void tick(float) {
        auto now=std::chrono::steady_clock::now();
        if((!m_socket||m_socket->getReadyState()==cocos2d::extension::WebSocket::State::CLOSED)
            &&(m_lastReconnectAttempt.time_since_epoch().count()==0||now-m_lastReconnectAttempt>std::chrono::seconds(3))){
            m_lastReconnectAttempt=now;
            connectSocket();
        }
        if (!m_ready || m_pending) return;
        auto current = capture();
        if (current && *current != m_lastSnapshot) postSnapshot(*current);
    }

    void onTask(web::WebTask::Event* event) {
        m_pending = false;
        if (event->isCancelled()) return;
        auto response = event->getValue();
        if (!response) return;
        if (!response->ok()) {
            if (response->code() == 409) requestSnapshot();
            else log::warn("GD+ editor sync request failed with HTTP {}.", response->code());
            return;
        }
        auto parsed = response->json();
        if (!parsed) return;
        auto data = parsed.unwrap();
        if (m_request == Request::Snapshot) {
            auto snapshot = data["snapshot"];
            if (!snapshot.isNull()) {
                auto revision = snapshot["revision"].asInt();
                auto operation = snapshot["operation"];
                auto objects = operation["objects"].asString();
                if (objects) handleRemoteSnapshot(objects.unwrap(), revision ? revision.unwrap() : 0);
            } else {
                auto current = capture();
                if (current) m_lastSnapshot = *current;
            }
            m_ready = true;
            m_request = Request::None;
            return;
        }
        if (m_request == Request::Post) {
            auto revision = data["revision"].asInt();
            if (revision) m_revision = std::max(m_revision, revision.unwrap());
            m_lastSnapshot = m_pendingSnapshot;
            m_pendingSnapshot.clear();
            m_request = Request::None;
        }
    }

public:
    bool init(EditorUI* ui) {
        if (!CCNode::init()) return false;
        m_ui = ui;
        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        m_session = Mod::get()->getSavedValue<std::string>("gdplus-editor-session-id", "");
        if (m_token.empty() || m_session.empty()) return true;

        m_listener.bind(this, &EditorSyncNode::onTask);
        if (auto current = capture()) m_lastSnapshot = *current;
        connectSocket();
        requestSnapshot();
        this->schedule(schedule_selector(EditorSyncNode::tick), 1.0f);
        return true;
    }

    void sendSelection(CCPoint point, CCArray* selected) {
        if(!m_socket||m_socket->getReadyState()!=cocos2d::extension::WebSocket::State::OPEN)return;
        auto now=std::chrono::steady_clock::now();
        if(m_lastSelectionSent.time_since_epoch().count()!=0&&now-m_lastSelectionSent<std::chrono::milliseconds(90))return;
        m_lastSelectionSent=now;
        std::string ids="[";
        if(selected)for(unsigned int i=0;i<selected->count()&&i<100;++i){
            auto object=static_cast<GameObject*>(selected->objectAtIndex(i));
            if(!object)continue;
            if(ids.size()>1)ids+=",";
            ids+=fmt::format("\\"{}\\"",object->m_uniqueID);
        }
        ids+="]";
        m_socket->send(fmt::format(R"({{"event":"editor.selection","data":{{"x":{:.2f},"y":{:.2f},"objectIds":{}}}}})",point.x,point.y,ids));
    }

    void sendCursor(CCPoint point) {
        if(!m_socket||m_socket->getReadyState()!=cocos2d::extension::WebSocket::State::OPEN)return;
        auto now=std::chrono::steady_clock::now();
        if(m_lastCursorSent.time_since_epoch().count()!=0&&now-m_lastCursorSent<std::chrono::milliseconds(50))return;
        m_lastCursorSent=now;
        m_socket->send(fmt::format(R"({{"event":"editor.cursor","data":{{"x":{:.2f},"y":{:.2f}}}}})",point.x,point.y));
    }

    void onOpen(cocos2d::extension::WebSocket*) override {
        log::info("GD+ editor collaboration connected.");
        requestSnapshot();
    }

    void onMessage(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::Data const& message) override {
        if (!message.bytes || message.len <= 0) return;
        auto parsed = matjson::parse(std::string(message.bytes, static_cast<size_t>(message.len)));
        if (!parsed) return;
        auto data = parsed.unwrap();
        auto event = data["event"].asString();
        if (!event) return;
        if (event.unwrap() == "editor.ready") {
            auto revision = data["data"]["revision"].asInt();
            if (revision) m_revision = std::max(m_revision, revision.unwrap());
            requestSnapshot();
            return;
        }
        if(event.unwrap()=="editor.cursor"){receiveCursor(data["data"]);return;}
        if(event.unwrap()=="editor.selection"){receiveSelection(data["data"]);return;}
        if(event.unwrap()=="editor.member.left"){
            auto id=data["data"]["playerId"].asString();
            if(id){
                auto key=id.unwrap();
                auto it=m_remoteCursors.find(key);
                if(it!=m_remoteCursors.end()){it->second->removeFromParent();m_remoteCursors.erase(it);}
                auto selection=m_remoteSelections.find(key);
                if(selection!=m_remoteSelections.end()){
                    for(auto label:selection->second)if(label)label->removeFromParent();
                    m_remoteSelections.erase(selection);
                }
            }
            return;
        }
        if (event.unwrap() != "editor.operation") return;
        auto payload = data["data"];
        auto revision = payload["revision"].asInt();
        auto operation = payload["operation"];
        auto type = operation["type"].asString();
        auto objects = operation["objects"].asString();
        if (!revision || !type || type.unwrap() != "snapshot" || !objects) return;
        if (revision.unwrap() <= m_revision && objects.unwrap() == m_lastSnapshot) return;
        handleRemoteSnapshot(objects.unwrap(), revision.unwrap());
    }

    void onClose(cocos2d::extension::WebSocket*) override {
        log::info("GD+ editor collaboration disconnected.");
    }

    void onError(cocos2d::extension::WebSocket*, cocos2d::extension::WebSocket::ErrorCode) override {
        log::warn("GD+ editor collaboration WebSocket error.");
    }

    ~EditorSyncNode() override {
        if (m_socket) {
            m_socket->close();
            delete m_socket;
            m_socket = nullptr;
        }
    }

    static EditorSyncNode* create(EditorUI* ui) {
        auto node = new EditorSyncNode();
        if (node && node->init(ui)) {
            node->autorelease();
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }
};
}

class $modify(GDPlusEditorSyncUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        if (auto sync = EditorSyncNode::create(this)) {
            sync->setID("gdplus-editor-sync"_spr);
            this->addChild(sync);
        }
        return true;
    }
    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        EditorUI::ccTouchMoved(touch,event);
        if(auto sync=this->getChildByID("gdplus-editor-sync"_spr)){
            auto node=static_cast<EditorSyncNode*>(sync);
            node->sendCursor(touch->getLocation());
            node->sendSelection(touch->getLocation(),this->getSelectedObjects());
        }
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        auto handled=EditorUI::ccTouchBegan(touch,event);
        if(auto sync=this->getChildByID("gdplus-editor-sync"_spr))
            static_cast<EditorSyncNode*>(sync)->sendCursor(touch->getLocation());
        return handled;
    }
    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        EditorUI::ccTouchEnded(touch,event);
        if(auto sync=this->getChildByID("gdplus-editor-sync"_spr))
            static_cast<EditorSyncNode*>(sync)->sendSelection(touch->getLocation(),this->getSelectedObjects());
    }
};
