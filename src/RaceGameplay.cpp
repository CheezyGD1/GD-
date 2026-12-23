#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <string>

using namespace geode::prelude;

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
}

class $modify(GDPlusRacePlayLayer, PlayLayer) {
    struct Fields {
        EventListener<web::WebTask> listener;
        float elapsed = 0.f;
        bool requestPending = false;
        bool attemptPending = false;
        bool finishSent = false;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        m_fields->listener.bind(this, &GDPlusRacePlayLayer::onRaceRequest);
        return true;
    }

    void onRaceRequest(web::WebTask::Event* event) {
        m_fields->requestPending = false;
        if (event->isCancelled()) {
            log::debug("GD+ race progress request cancelled");
            return;
        }
        auto response = event->getValue();
        if (response && !response->ok()) {
            log::debug("GD+ race progress returned HTTP {}", response->code());
        }
    }

    void sendRaceUpdate(bool finish) {
        auto token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");
        if (token.empty() || room.empty() || m_fields->requestPending) return;

        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + token);
        if (finish) {
            request.header("Content-Type", "application/json");
            request.bodyString("{}");
            m_fields->listener.setFilter(request.send("POST", std::string(API) + "/v1/races/" + room + "/finish"));
            m_fields->finishSent = true;
        } else {
            auto progress = getCurrentPercentInt();
            auto body = fmt::format(R"({{"progress":{},"newAttempt":{}}})",
                progress, m_fields->attemptPending ? "true" : "false");
            request.header("Content-Type", "application/json");
            request.bodyString(body);
            m_fields->listener.setFilter(request.send("POST", std::string(API) + "/v1/races/" + room + "/progress"));
            m_fields->attemptPending = false;
        }
        m_fields->requestPending = true;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        auto room = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");
        auto selectedLevel = Mod::get()->getSavedValue<int>("gdplus-race-level", 0);
        if (room.empty() || selectedLevel <= 0 || !m_level || m_level->m_levelID != selectedLevel) return;

        auto status = Mod::get()->getSavedValue<std::string>("gdplus-race-status", "");
        if (status != "racing") return;

        if (getCurrentPercentInt() >= 100 && !m_fields->finishSent) {
            sendRaceUpdate(true);
            return;
        }

        m_fields->elapsed += dt;
        if (m_fields->elapsed >= 1.f) {
            m_fields->elapsed = 0.f;
            sendRaceUpdate(false);
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (player == m_player1) m_fields->attemptPending = true;
    }
};
