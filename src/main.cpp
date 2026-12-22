#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

using namespace geode::prelude;

// First in-game GD+ entry point. This deliberately stays small while the
// feature screens are implemented incrementally and tested against the
// user's exact Geode/iOS loader version.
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
            "GD+",
            "Welcome to GD+!\n\n"
            "The in-game entry point is working. "
            "Friends, Parties, Race, Watch, Editor Collab, "
            "and Deco Templates are being added in stages.",
            "Close"
        )->show();
    }
};

$on_mod(Loaded) {
    log::info("GD+ loaded — main-menu entry point registered.");
}
