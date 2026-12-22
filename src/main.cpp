#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include "FeatureRegistry.hpp"

using namespace geode::prelude;

// GD+ currently exposes two separate main-menu destinations: the hub and Race.
// Race is intentionally a separate entry, not a sub-page hidden in the hub.
class $modify(GDPlusMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }

        auto menu = CCMenu::create();
        if (!menu) {
            log::warn("GD+ menu container could not be created");
            return true;
        }

        auto hubButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("GD+"),
            this,
            menu_selector(GDPlusMenuLayer::onGDPlus)
        );
        auto raceButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("RACE"),
            this,
            menu_selector(GDPlusMenuLayer::onRace)
        );

        if (hubButton) {
            hubButton->setPosition(ccp(-58.0f, 0.0f));
            menu->addChild(hubButton);
        }
        if (raceButton) {
            raceButton->setPosition(ccp(58.0f, 0.0f));
            menu->addChild(raceButton);
        }

        menu->setPosition(ccp(
            CCDirector::sharedDirector()->getWinSize().width / 2.0f,
            CCDirector::sharedDirector()->getWinSize().height * 0.78f
        ));
        this->addChild(menu, 100);
        return true;
    }

    void onGDPlus(CCObject*) {
        FLAlertLayer::create(
            "GD+ Hub",
            gdplus::makeHubSummary(),
            "Close"
        )->show();
    }

    void onRace(CCObject*) {
        FLAlertLayer::create(
            "GD+ RACE",
            gdplus::makeRaceSummary(),
            "Close"
        )->show();
    }
};

$on_mod(Loaded) {
    log::info("GD+ loaded — hub and separate Race entry points registered.");
}
