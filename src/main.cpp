#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include "FeatureRegistry.hpp"

void showGDPlusRacePopup();
void showGDPlusFriendsPopup();
void showGDPlusSocialPopup();
void showGDPlusWatchPopup();
void showGDPlusLivePopup();
void showGDPlusCollabPopup();

using namespace geode::prelude;

#if defined(GDPLUS_IOS_NO_COLLAB)
void showGDPlusCollabPopup() {
    FLAlertLayer::create(
        "Collaboration unavailable",
        "Live editor collaboration is not included in this iOS build yet.",
        "OK"
    )->show();
}
#endif

class GDPlusHubPopup : public Popup {
    bool init() override {
        if (!Popup::init(450.f, 270.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+ HUB");
        auto description = CCLabelBMFont::create(
            "Your Geometry Dash social hub.",
            "chatFont.fnt"
        );
        description->setScale(.42f);
        description->setWidth(285.f);
        m_mainLayer->addChildAtPosition(description, Anchor::Center, {0.f, 38.f});
        auto add = [this](char const* title, auto callback, float x) {
            auto button = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(title, "goldFont.fnt", "GJ_button_01.png", .65f),
                this, callback
            );
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, {x, -25.f});
        };
        add("Friends", menu_selector(GDPlusHubPopup::onFriends), -160.f);
        add("Social", menu_selector(GDPlusHubPopup::onSocial), -80.f);
        add("Race", menu_selector(GDPlusHubPopup::onRace), 0.f);
        add("Watch", menu_selector(GDPlusHubPopup::onWatch), 80.f);
        add("Collab", menu_selector(GDPlusHubPopup::onCollab), 160.f);
        auto live = CCMenuItemSpriteExtra::create(ButtonSprite::create("GD Live", "goldFont.fnt", "GJ_button_01.png", .65f), this, menu_selector(GDPlusHubPopup::onLive));
        m_buttonMenu->addChildAtPosition(live, Anchor::Center, {0.f, -75.f});
        return true;
    }
    void onFriends(CCObject*) { showGDPlusFriendsPopup(); }
    void onSocial(CCObject*) { showGDPlusSocialPopup(); }
    void onRace(CCObject*) { showGDPlusRacePopup(); }
    void onWatch(CCObject*) { showGDPlusWatchPopup(); }
    void onLive(CCObject*) { showGDPlusLivePopup(); }
    void onCollab(CCObject*) { showGDPlusCollabPopup(); }
public:
    static GDPlusHubPopup* create() {
        auto ret = new GDPlusHubPopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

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
            ButtonSprite::create("GD+", "goldFont.fnt", "GJ_button_01.png", 0.65f),
            this,
            menu_selector(GDPlusMenuLayer::onGDPlus)
        );
        auto raceButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("RACE", "goldFont.fnt", "GJ_button_01.png", 0.65f),
            this,
            menu_selector(GDPlusMenuLayer::onRace)
        );
        auto friendsButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("FRIENDS", "goldFont.fnt", "GJ_button_01.png", 0.65f),
            this,
            menu_selector(GDPlusMenuLayer::onFriends)
        );
        auto socialButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("SOCIAL", "goldFont.fnt", "GJ_button_01.png", 0.65f),
            this,
            menu_selector(GDPlusMenuLayer::onSocial)
        );

        if (hubButton) {
            hubButton->setPosition(ccp(-150.0f, 0.0f));
            menu->addChild(hubButton);
        }
        if (raceButton) {
            raceButton->setPosition(ccp(150.0f, 0.0f));
            menu->addChild(raceButton);
        }
        if (friendsButton) {
            friendsButton->setPosition(ccp(-50.0f, 0.0f));
            menu->addChild(friendsButton);
        }
        if (socialButton) {
            socialButton->setPosition(ccp(50.0f, 0.0f));
            menu->addChild(socialButton);
        }

        menu->setPosition(ccp(
            CCDirector::sharedDirector()->getWinSize().width / 2.0f,
            CCDirector::sharedDirector()->getWinSize().height * 0.78f
        ));
        this->addChild(menu, 100);
        return true;
    }

    void onGDPlus(CCObject*) {
        if (auto popup = GDPlusHubPopup::create()) popup->show();
    }

    void onRace(CCObject*) {
        showGDPlusRacePopup();
    }

    void onFriends(CCObject*) {
        showGDPlusFriendsPopup();
    }

    void onSocial(CCObject*) {
        showGDPlusSocialPopup();
    }
};

$on_mod(Loaded) {
    log::info("GD+ loaded — hub and separate Race entry points registered.");
}
