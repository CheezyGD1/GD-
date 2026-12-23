#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <string>
#include <algorithm>
#include <vector>

using namespace geode::prelude;

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
}

class $modify(GDPlusRacePlayLayer, PlayLayer) {
    struct Fields {
        EventListener<web::WebTask> listener;
        EventListener<web::WebTask> snapshotListener;
        float elapsed = 0.f;
        float snapshotElapsed = 0.f;
        bool requestPending = false;
        bool snapshotPending = false;
        bool attemptPending = false;
        bool finishSent = false;
        CCLayer* hudRoot = nullptr;
        CCLabelBMFont* hudTitle = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        m_fields->listener.bind(this, &GDPlusRacePlayLayer::onRaceRequest);
        m_fields->snapshotListener.bind(this, &GDPlusRacePlayLayer::onSnapshotRequest);
        return true;
    }

    bool isSelectedRaceLevel() {
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");
        auto selectedLevel = Mod::get()->getSavedValue<int>("gdplus-race-level", 0);
        return !room.empty() && selectedLevel > 0 && m_level && m_level->m_levelID == selectedLevel;
    }

    void ensureHud() {
        if (m_fields->hudRoot) return;
        auto size = CCDirector::sharedDirector()->getWinSize();
        m_fields->hudRoot = CCLayer::create();
        m_fields->hudRoot->setPosition({0.f, 0.f});
        m_fields->hudRoot->setZOrder(1000);
        this->addChild(m_fields->hudRoot);

        m_fields->hudTitle = CCLabelBMFont::create("GD+ RACE", "bigFont.fnt");
        m_fields->hudTitle->setScale(.42f);
        m_fields->hudTitle->setAnchorPoint({0.f, .5f});
        m_fields->hudTitle->setPosition({size.width * .12f, size.height - 18.f});
        m_fields->hudRoot->addChild(m_fields->hudTitle);
    }

    void onRaceRequest(web::WebTask::Event* event) {
        m_fields->requestPending = false;
        if (event->isCancelled()) return;
        auto response = event->getValue();
        if (response && !response->ok()) {
            log::debug("GD+ race progress returned HTTP {}", response->code());
        }
    }

    void onSnapshotRequest(web::WebTask::Event* event) {
        m_fields->snapshotPending = false;
        if (event->isCancelled()) return;
        auto response = event->getValue();
        if (!response || !response->ok()) return;
        auto parsed = response->json();
        if (!parsed) return;
        auto race = parsed.unwrap()["race"];
        auto players = race["players"].asArray();
        if (!players) return;

        ensureHud();
        m_fields->hudRoot->removeAllChildrenWithCleanup(true);
        m_fields->hudTitle = CCLabelBMFont::create("GD+ RACE", "bigFont.fnt");
        m_fields->hudTitle->setScale(.42f);
        m_fields->hudTitle->setAnchorPoint({0.f, .5f});

        auto size = CCDirector::sharedDirector()->getWinSize();
        float left = size.width * .12f;
        float width = size.width * .76f;
        float top = size.height - 20.f;
        m_fields->hudTitle->setPosition({left, top});
        m_fields->hudRoot->addChild(m_fields->hudTitle);

        auto bar = CCLayerColor::create(ccc4(20, 20, 20, 190), width, 7.f);
        bar->setPosition({left, top - 17.f});
        m_fields->hudRoot->addChild(bar);

        auto ownToken = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        (void)ownToken;
        int row = 0;
        for (auto const& player : players.unwrap()) {
            auto name = player["name"].asString();
            auto progress = player["progress"].asInt();
            auto place = player["place"].asInt();
            auto finished = player["finished"].asBool();
            int percent = progress ? std::max(0, std::min(100, progress.unwrap())) : 0;
            float markerX = left + width * (static_cast<float>(percent) / 100.f);

            auto marker = CCLayerColor::create(
                row == 0 ? ccc4(255, 215, 0, 255) : ccc4(90, 190, 255, 255), 9.f, 9.f);
            marker->setPosition({markerX - 4.5f, top - 18.f});
            m_fields->hudRoot->addChild(marker);

            std::string line = name ? name.unwrap() : "Player";
            line += fmt::format("  {}%", percent);
            if (finished && finished.unwrap() && place && place.unwrap() > 0) {
                line += fmt::format("  #{}", place.unwrap());
            }
            auto label = CCLabelBMFont::create(line.c_str(), "chatFont.fnt");
            label->setScale(.34f);
            label->setAnchorPoint({0.f, .5f});
            label->setPosition({left, top - 32.f - (row * 12.f)});
            m_fields->hudRoot->addChild(label);
            ++row;
            if (row >= 8) break;
        }
    }

    void requestRaceSnapshot() {
        if (m_fields->snapshotPending) return;
        auto token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");
        if (token.empty() || room.empty()) return;

        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + token);
        m_fields->snapshotListener.setFilter(
            request.get(std::string(API) + "/v1/races/" + room));
        m_fields->snapshotPending = true;
    }

    void sendRaceUpdate(bool finish) {
        auto token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        auto room = Mod::get()->getSavedValue<std::string>("gdplus-race-room", "");
        if (token.empty() || room.empty() || m_fields->requestPending) return;

        web::WebRequest request;
        request.header("Accept", "application/json");
        request.header("Authorization", "Bearer " + token);
        request.header("Content-Type", "application/json");
        if (finish) {
            request.bodyString("{}");
            m_fields->listener.setFilter(request.send("POST", std::string(API) + "/v1/races/" + room + "/finish"));
            m_fields->finishSent = true;
        } else {
            auto progress = getCurrentPercentInt();
            auto body = fmt::format(R"({{"progress":{},"newAttempt":{}}})",
                progress, m_fields->attemptPending ? "true" : "false");
            request.bodyString(body);
            m_fields->listener.setFilter(request.send("POST", std::string(API) + "/v1/races/" + room + "/progress"));
            m_fields->attemptPending = false;
        }
        m_fields->requestPending = true;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!isSelectedRaceLevel()) {
            if (m_fields->hudRoot) m_fields->hudRoot->setVisible(false);
            return;
        }

        auto status = Mod::get()->getSavedValue<std::string>("gdplus-race-status", "");
        if (status != "racing") {
            if (m_fields->hudRoot) m_fields->hudRoot->setVisible(false);
            return;
        }

        ensureHud();
        m_fields->hudRoot->setVisible(true);

        if (getCurrentPercentInt() >= 100 && !m_fields->finishSent) {
            sendRaceUpdate(true);
        }

        m_fields->elapsed += dt;
        if (m_fields->elapsed >= 1.f) {
            m_fields->elapsed = 0.f;
            sendRaceUpdate(false);
        }

        m_fields->snapshotElapsed += dt;
        if (m_fields->snapshotElapsed >= 1.5f) {
            m_fields->snapshotElapsed = 0.f;
            requestRaceSnapshot();
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (player == m_player1) m_fields->attemptPending = true;
    }
};
