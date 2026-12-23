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

#if defined(GDPLUS_NO_WEBSOCKETS)
void showGDPlusCollabPopup() {
    FLAlertLayer::create("Collaboration unavailable",
        "Live editor collaboration is not included in this iOS build yet.", "OK")->show();
}
#endif

class GDPlusHubPopup : public Popup {
    bool init() override {
        if (!Popup::init(360.f, 230.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+");
        auto add = [this](char const* title, SEL_MenuHandler callback, float x, float y) {
            auto button = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(title, "goldFont.fnt", "GJ_button_01.png", 0.55f),
                this, callback);
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, {x, y});
        };
        add("Friends", menu_selector(GDPlusHubPopup::onFriends), -100.f, 25.f);
        add("Social", menu_selector(GDPlusHubPopup::onSocial), 0.f, 25.f);
        add("Watch", menu_selector(GDPlusHubPopup::onWatch), 100.f, 25.f);
        add("Live", menu_selector(GDPlusHubPopup::onLive), -50.f, -35.f);
        add("Party", menu_selector(GDPlusHubPopup::onParty), 50.f, -35.f);
        add("Collab", menu_selector(GDPlusHubPopup::onCollab), 0.f, -90.f);
        return true;
    }
    void onFriends(CCObject*) { showGDPlusFriendsPopup(); }
    void onSocial(CCObject*) { showGDPlusSocialPopup(); }
    void onWatch(CCObject*) { showGDPlusWatchPopup(); }
    void onLive(CCObject*) { showGDPlusLivePopup(); }
    void onParty(CCObject*) { showGDPlusSocialPopup(); }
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
        if (!MenuLayer::init()) return false;

        auto win = CCDirector::sharedDirector()->getWinSize();
        auto addCircle = [this](char const* frame, CCPoint pos, SEL_MenuHandler callback, char const* id) {
            auto top = CCSprite::createWithSpriteFrameName(frame);
            if (!top) return;
            auto sprite = CircleButtonSprite::create(top, CircleBaseColor::Green, CircleBaseSize::Small);
            if (!sprite) return;
            auto item = CCMenuItemSpriteExtra::create(sprite, this, callback);
            if (!item) return;
            item->setID(id);
            auto menu = CCMenu::create();
            menu->setID(std::string(id) + "-menu");
            menu->addChild(item);
            menu->setPosition(pos);
            this->addChild(menu, 100);
        };

        // Compact circular GD+ entry near the lower Globed/mod-button row.
        addCircle("GJ_plusButton_001.png", ccp(win.width * 0.77f, 35.f),
            menu_selector(GDPlusMenuLayer::onGDPlus), "gdplus-hub-button");
        // Social uses the familiar profile/person icon.
        addCircle("GJ_profileButton_001.png", ccp(win.width * 0.84f, 35.f),
            menu_selector(GDPlusMenuLayer::onSocial), "gdplus-social-button");

        // Race entry is a two-flags style button positioned by the Map Packs entry when available.
        CCPoint racePos = ccp(win.width * 0.92f, 35.f);
        if (auto mapPacks = this->getChildByID("map-packs-button")) {
            auto world = mapPacks->getParent()->convertToWorldSpace(mapPacks->getPosition());
            racePos = ccp(world.x + mapPacks->getScaledContentWidth() + 12.f, world.y);
        }
        addCircle("GJ_raceButton_001.png", racePos,
            menu_selector(GDPlusMenuLayer::onRace), "gdplus-race-button");
        return true;
    }

    void onGDPlus(CCObject*) { if (auto popup = GDPlusHubPopup::create()) popup->show(); }
    void onRace(CCObject*) { showGDPlusRacePopup(); }
    void onSocial(CCObject*) { showGDPlusSocialPopup(); }
};

$on_mod(Loaded) {
    log::info("GD+ loaded — compact circular hub, social and race entries registered.");
}
