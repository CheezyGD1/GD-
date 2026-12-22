#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include "FeatureRegistry.hpp"

using namespace geode::prelude;

// First in-game GD+ entry point. Feature status is centralized in
// FeatureRegistry.hpp so the hub can grow without duplicating its directory.
class $modify(GDPlusMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }

        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("GD+"),
            this,
            menu_selector(GDPlusMenuLayer::onGDPlus)
        );

        if (!button) {
            log::warn("GD+ main-menu button could not be created");
            return true;
        }

        auto menu = CCMenu::create();
        if (!menu) {
            log::warn("GD+ main-menu container could not be created");
            return true;
        }

        menu->addChild(button);
        menu->setPosition(
            ccp(
                CCDirector::sharedDirector()->getWinSize().width / 2.0f,
                CCDirector::sharedDirector()->getWinSize().height * 0.78f
            )
        );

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
};

$on_mod(Loaded) {
    log::info("GD+ loaded — hub entry point registered.");
}
