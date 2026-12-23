#include <Geode/Geode.hpp>
#include <algorithm>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/utils/web.hpp>
#include <string>

using namespace geode::prelude;

namespace {
constexpr char const* API = "https://gdplus-race-api.onrender.com";

std::string liveDeviceName() {
#if defined(GEODE_IS_IOS)
    return "iOS";
#elif defined(GEODE_IS_ANDROID)
    return "Android";
#elif defined(GEODE_IS_WINDOWS)
    return "Windows";
#elif defined(GEODE_IS_MAC)
    return "macOS";
#else
    return "Desktop";
#endif
}

class LiveTelemetryAgent : public CCNode {
    EventListener<web::WebTask> m_listener;
    bool m_pending = false;
    int m_queuedTaps = 0;
    float m_x = 0.5f;
    float m_y = 0.5f;
    int m_iconId = 0;

    void sendQueued() {
        if (m_pending || m_queuedTaps <= 0) return;

        auto token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-live-room-id", "");
        if (token.empty() || room.empty()) {
            m_queuedTaps = 0;
            return;
        }

        auto count = std::min(m_queuedTaps, 10);
        m_queuedTaps -= count;
        auto body = fmt::format(
            R"({{"device":"{}","iconType":"player","iconId":{},"tap":{{"x":{},"y":{}}},"tapCount":{}}})",
            liveDeviceName(), m_iconId, m_x, m_y, count
        );

        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + token);
        request.header("Content-Type", "application/json");
        request.bodyString(body);
        m_pending = true;
        m_listener.setFilter(request.post(
            std::string(API) + "/v1/live/sessions/" + room + "/telemetry"
        ));
    }

    void onTask(web::WebTask::Event* event) {
        m_pending = false;
        if (event->isCancelled()) return;
        if (m_queuedTaps > 0) sendQueued();
    }

    bool init() {
        if (!CCNode::init()) return false;
        m_listener.bind(this, &LiveTelemetryAgent::onTask);
        return true;
    }

public:
    static LiveTelemetryAgent* get() {
        static Ref<LiveTelemetryAgent> instance;
        if (!instance) {
            auto created = new LiveTelemetryAgent();
            if (created && created->init()) {
                created->autorelease();
                instance = created;
            } else {
                CC_SAFE_DELETE(created);
            }
        }
        return instance;
    }

    void record(PlayerObject* player) {
        if (!player) return;
        auto token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-live-room-id", "");
        if (token.empty() || room.empty()) return;

        auto size = CCDirector::sharedDirector()->getWinSize();
        if (size.width <= 0.f || size.height <= 0.f) return;
        auto parent = player->getParent();
        auto point = parent ? parent->convertToWorldSpace(player->getPosition()) : player->getPosition();
        m_x = std::clamp(point.x / size.width, 0.f, 1.f);
        m_y = std::clamp(1.f - point.y / size.height, 0.f, 1.f);
        m_iconId = GameManager::sharedState()->getPlayerFrame();
        ++m_queuedTaps;
        if (!m_pending) sendQueued();
    }
};
}

class $modify(GDPlusLivePlayerObject, PlayerObject) {
    bool pushButton(PlayerButton button) {
        auto result = PlayerObject::pushButton(button);
        if (button == PlayerButton::Jump) {
            if (auto agent = LiveTelemetryAgent::get()) agent->record(this);
        }
        return result;
    }
};
