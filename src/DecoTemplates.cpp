#include "TemplateStore.hpp"

#include <Geode/Geode.hpp>
#include <algorithm>
#include <sstream>

using namespace geode::prelude;

class DecoTemplatesPopup : public Popup {
    EditorUI* m_ui = nullptr;
    std::vector<gdplus::templates::Item> m_items;

    static std::vector<std::string> split(std::string const& value, char delim) {
        std::vector<std::string> out;
        std::stringstream stream(value);
        std::string part;
        while (std::getline(stream, part, delim)) out.push_back(part);
        return out;
    }

    void addThumbnail(CCNode* card, gdplus::templates::Item const& item) {
        auto preview = CCLayerColor::create(ccc4(18, 18, 24, 255), 88.f, 42.f);
        preview->setPosition({10.f, 24.f});
        card->addChild(preview);

        std::vector<CCPoint> points;
        std::stringstream stream(item.objects);
        std::string object;
        float minX = 0.f, maxX = 0.f, minY = 0.f, maxY = 0.f;
        bool first = true;
        while (std::getline(stream, object, ';')) {
            auto p2 = object.find(",2,");
            auto p3 = object.find(",3,", p2 == std::string::npos ? 0 : p2 + 3);
            if (p2 == std::string::npos || p3 == std::string::npos) continue;
            auto xEnd = object.find(',', p2 + 3);
            auto yEnd = object.find(',', p3 + 3);
            float x = 0.f, y = 0.f;
            try {
                x = std::stof(object.substr(p2 + 3, xEnd == std::string::npos ? std::string::npos : xEnd - p2 - 3));
                y = std::stof(object.substr(p3 + 3, yEnd == std::string::npos ? std::string::npos : yEnd - p3 - 3));
            } catch (...) { continue; }
            points.push_back({x, y});
            if (first) { minX = maxX = x; minY = maxY = y; first = false; }
            else { minX = std::min(minX, x); maxX = std::max(maxX, x); minY = std::min(minY, y); maxY = std::max(maxY, y); }
        }
        float spanX = std::max(1.f, maxX - minX);
        float spanY = std::max(1.f, maxY - minY);
        for (auto const& p : points) {
            auto dot = CCLayerColor::create(ccc4(255, 213, 48, 255), 4.f, 4.f);
            dot->setPosition({42.f + ((p.x - minX) / spanX) * 38.f, 3.f + ((p.y - minY) / spanY) * 34.f});
            preview->addChild(dot);
        }

        auto name = CCLabelBMFont::create(item.name.c_str(), "bigFont.fnt");
        name->setScale(0.38f);
        name->setPosition({54.f, 12.f});
        card->addChild(name);
        auto count = CCLabelBMFont::create((std::to_string(points.size()) + " objects").c_str(), "chatFont.fnt");
        count->setScale(0.34f);
        count->setPosition({54.f, 5.f});
        card->addChild(count);
    }

    void buildUI() {
        m_items = gdplus::templates::load();
        auto title = CCLabelBMFont::create("Deco Templates", "goldFont.fnt");
        title->setScale(0.75f);
        m_mainLayer->addChildAtPosition(title, Anchor::Top, {0.f, -20.f});
        auto subtitle = CCLabelBMFont::create("Select objects, then tap + to save a template.", "chatFont.fnt");
        subtitle->setScale(0.48f);
        m_mainLayer->addChildAtPosition(subtitle, Anchor::Top, {0.f, -42.f});

        if (m_items.empty()) {
            auto empty = CCLabelBMFont::create("Your template library is empty.", "bigFont.fnt");
            empty->setScale(0.55f);
            m_mainLayer->addChildAtPosition(empty, Anchor::Center, {0.f, 12.f});
        } else {
            size_t shown = std::min<size_t>(m_items.size(), 6);
            for (size_t i = 0; i < shown; ++i) {
                auto card = CCNode::create();
                card->setContentSize({108.f, 72.f});
                card->addChild(CCLayerColor::create(ccc4(45, 43, 35, 255), 108.f, 72.f));
                addThumbnail(card, m_items[i]);
                auto button = CCMenuItemSpriteExtra::create(card, this, menu_selector(DecoTemplatesPopup::onTemplate));
                button->setTag(static_cast<int>(i));
                float col = static_cast<float>(i % 3);
                float row = static_cast<float>(i / 3);
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {-132.f + col * 132.f, 42.f - row * 82.f});
            }
            if (m_items.size() > shown) {
                auto more = CCLabelBMFont::create((std::to_string(m_items.size() - shown) + " more saved (first 6 shown)").c_str(), "chatFont.fnt");
                more->setScale(0.42f);
                m_mainLayer->addChildAtPosition(more, Anchor::Bottom, {0.f, 31.f});
            }
        }

        auto add = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("+ Save Selection", "goldFont.fnt", "GJ_button_01.png", 0.75f),
            this, menu_selector(DecoTemplatesPopup::onAdd)
        );
        m_buttonMenu->addChildAtPosition(add, Anchor::Bottom, {0.f, 0.f});
    }

    bool init(EditorUI* ui) {
        if (!Popup::init(420.f, 270.f)) return false;
        m_ui = ui;
        buildUI();
        return true;
    }

    void onTemplate(CCObject* sender) {
        int index = static_cast<CCNode*>(sender)->getTag();
        if (index < 0 || static_cast<size_t>(index) >= m_items.size()) return;
        std::string message;
        bool ok = gdplus::templates::place(m_ui, m_items[static_cast<size_t>(index)], message);
        Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Warning)->show();
    }

    void onAdd(CCObject*) {
        std::string message;
        bool ok = gdplus::templates::saveSelection(m_ui, message);
        if (!ok) {
            FLAlertLayer::create("Deco Templates", message, "OK")->show();
            return;
        }
        Notification::create(message, NotificationIcon::Success)->show();
        m_mainLayer->removeAllChildrenWithCleanup(true);
        m_buttonMenu->removeAllChildrenWithCleanup(true);
        buildUI();
    }

public:
    static DecoTemplatesPopup* create(EditorUI* ui) {
        auto ret = new DecoTemplatesPopup();
        if (ret && ret->init(ui)) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

class $modify(GDPlusEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Templates", "goldFont.fnt", "GJ_button_02.png", 0.65f),
            this, menu_selector(GDPlusEditorUI::onGDPlusTemplates)
        );
        if (!button) return true;
        auto menu = CCMenu::create();
        menu->setID("gdplus-deco-templates-menu"_spr);
        menu->addChild(button);
        this->addChild(menu, 100);
        auto win = CCDirector::sharedDirector()->getWinSize();
        CCPoint position = ccp(120.f, win.height * 0.5f + 75.f);
        if (auto playback = this->getChildByID("playback-menu")) {
            if (auto music = playback->getChildByID("music-playback-button")) {
                auto world = playback->convertToWorldSpace(music->getPosition());
                position = ccp(world.x + music->getScaledContentWidth() * 0.5f + 34.f, world.y);
            }
        }
        menu->setPosition(position);
        return true;
    }
    void onGDPlusTemplates(CCObject*) {
        if (auto popup = DecoTemplatesPopup::create(this)) popup->show();
    }
};
