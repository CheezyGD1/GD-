#include "TemplateStore.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <sstream>

using namespace geode::prelude;

class DecoTemplatesPopup : public Popup {
    EditorUI* m_ui = nullptr;
    std::vector<gdplus::templates::Item> m_items;
    int m_selected = -1;
    int m_page = 0;
    static constexpr int PAGE_SIZE = 6;
    CCTextInputNode* m_nameInput = nullptr;
    CCLabelBMFont* m_selectionLabel = nullptr;
    CCNode* m_content = nullptr;
    CCMenu* m_templateMenu = nullptr;

    void addThumbnail(CCNode* card, gdplus::templates::Item const& item) {
        if (!item.thumbnailPath.empty()) {
            auto image = CCSprite::create(item.thumbnailPath.c_str());
            if (image) {
                image->setPosition({54.f, 48.f});
                auto size = image->getContentSize();
                if (size.width > 0.f && size.height > 0.f) {
                    image->setScale(std::min(92.f / size.width, 46.f / size.height));
                }
                card->addChild(image);
            }
        }
        if (item.thumbnailPath.empty()) {
            auto placeholder = CCLabelBMFont::create("Preview unavailable", "chatFont.fnt");
            placeholder->setScale(0.38f);
            placeholder->setPosition({54.f, 48.f});
            card->addChild(placeholder);
        }

        auto name = CCLabelBMFont::create(item.name.c_str(), "bigFont.fnt");
        name->setScale(0.38f);
        name->setPosition({54.f, 12.f});
        card->addChild(name);
        auto count = CCLabelBMFont::create((std::to_string(std::count(item.objects.begin(), item.objects.end(), ';')) + " objects").c_str(), "chatFont.fnt");
        count->setScale(0.34f);
        count->setPosition({54.f, 5.f});
        card->addChild(count);
    }

    void deferredRefresh(float) {
        m_items = gdplus::templates::load();
        m_selected = m_items.empty() ? -1 : std::min(m_selected, static_cast<int>(m_items.size()) - 1);
        int pages = std::max(1, static_cast<int>((m_items.size() + PAGE_SIZE - 1) / PAGE_SIZE));
        m_page = std::clamp(m_page, 0, pages - 1);
        if (m_content) m_content->removeAllChildrenWithCleanup(true);
        if (m_templateMenu) m_templateMenu->removeAllChildrenWithCleanup(true);
        m_nameInput = nullptr;
        m_selectionLabel = nullptr;
        buildUI();
    }

    void refresh() {
        // Defer rebuilding until the current menu touch callback has returned.
        // Destroying the active CCMenuItem inside its own callback can leave
        // Cocos2d's touch dispatcher in a stuck state on iOS.
        this->unschedule(schedule_selector(DecoTemplatesPopup::deferredRefresh));
        this->scheduleOnce(schedule_selector(DecoTemplatesPopup::deferredRefresh), 0.f);
    }

    void buildUI() {
        m_items = gdplus::templates::load();
        auto title = CCLabelBMFont::create("Deco Templates", "goldFont.fnt");
        title->setScale(0.75f);
        m_content->addChildAtPosition(title, Anchor::Top, {0.f, -17.f});

        if (m_items.empty()) {
            auto empty = CCLabelBMFont::create("No templates yet — select objects and tap +.", "bigFont.fnt");
            empty->setScale(0.48f);
            m_content->addChildAtPosition(empty, Anchor::Center, {0.f, 38.f});
        } else {
            size_t start = static_cast<size_t>(m_page * PAGE_SIZE);
            size_t shown = std::min<size_t>(PAGE_SIZE, m_items.size() - start);
            for (size_t i = 0; i < shown; ++i) {
                size_t index = start + i;
                auto card = CCNode::create();
                card->setContentSize({108.f, 72.f});
                auto bg = CCLayerColor::create(
                    static_cast<int>(index) == m_selected ? ccc4(105, 83, 25, 255) : ccc4(45, 43, 35, 255),
                    108.f, 72.f
                );
                card->addChild(bg);
                addThumbnail(card, m_items[index]);
                auto button = CCMenuItemSpriteExtra::create(card, this, menu_selector(DecoTemplatesPopup::onSelect));
                button->setTag(static_cast<int>(index));
                float col = static_cast<float>(i % 3);
                float row = static_cast<float>(i / 3);
                m_templateMenu->addChildAtPosition(button, Anchor::Center, {-132.f + col * 132.f, 75.f - row * 78.f});
            }
            int pages = static_cast<int>((m_items.size() + PAGE_SIZE - 1) / PAGE_SIZE);
            auto pageLabel = CCLabelBMFont::create(fmt::format("Page {} / {}", m_page + 1, pages).c_str(), "chatFont.fnt");
            pageLabel->setScale(0.38f);
            m_content->addChildAtPosition(pageLabel, Anchor::Center, {0.f, -12.f});
            if (pages > 1) {
                auto previous = CCMenuItemSpriteExtra::create(
                    ButtonSprite::create("<", "goldFont.fnt", "GJ_button_02.png", 0.55f),
                    this, menu_selector(DecoTemplatesPopup::onPreviousPage)
                );
                auto next = CCMenuItemSpriteExtra::create(
                    ButtonSprite::create(">", "goldFont.fnt", "GJ_button_02.png", 0.55f),
                    this, menu_selector(DecoTemplatesPopup::onNextPage)
                );
                previous->setEnabled(m_page > 0);
                next->setEnabled(m_page + 1 < pages);
                m_templateMenu->addChildAtPosition(previous, Anchor::Center, {-75.f, -12.f});
                m_templateMenu->addChildAtPosition(next, Anchor::Center, {75.f, -12.f});
            }
        }

        m_selectionLabel = CCLabelBMFont::create(
            m_selected >= 0 ? ("Selected: " + m_items[static_cast<size_t>(m_selected)].name).c_str() : "Select a template",
            "chatFont.fnt"
        );
        m_selectionLabel->setScale(0.43f);
        m_content->addChildAtPosition(m_selectionLabel, Anchor::Bottom, {0.f, 47.f});

        m_nameInput = CCTextInputNode::create(145.f, 20.f, "New template name", "bigFont.fnt");
        m_nameInput->setPosition({-68.f, 23.f});
        m_content->addChildAtPosition(m_nameInput, Anchor::Bottom, {-66.f, 22.f});

        auto exportButton = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Export", "goldFont.fnt", "GJ_button_02.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onExport)
        );
        auto upload = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Upload", "goldFont.fnt", "GJ_button_01.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onUpload)
        );
        auto add = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("+ Save", "goldFont.fnt", "GJ_button_01.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onAdd)
        );
        auto place = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Place", "goldFont.fnt", "GJ_button_02.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onPlace)
        );
        auto rename = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Rename", "goldFont.fnt", "GJ_button_02.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onRename)
        );
        auto remove = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Delete", "goldFont.fnt", "GJ_button_06.png", 0.48f),
            this, menu_selector(DecoTemplatesPopup::onDelete)
        );
        m_templateMenu->addChildAtPosition(upload, Anchor::Bottom, {-170.f, 0.f});
        m_templateMenu->addChildAtPosition(add, Anchor::Bottom, {-102.f, 0.f});
        m_templateMenu->addChildAtPosition(place, Anchor::Bottom, {-34.f, 0.f});
        m_templateMenu->addChildAtPosition(exportButton, Anchor::Bottom, {34.f, 0.f});
        m_templateMenu->addChildAtPosition(rename, Anchor::Bottom, {102.f, 0.f});
        m_templateMenu->addChildAtPosition(remove, Anchor::Bottom, {170.f, 0.f});
    }

    bool init(EditorUI* ui) {
        if (!Popup::init(440.f, 300.f)) return false;
        this->setScale(0.82f);
        m_ui = ui;
        m_content = CCNode::create();
        m_templateMenu = CCMenu::create();
        if (!m_content || !m_templateMenu) return false;
        m_mainLayer->addChild(m_content);
        m_mainLayer->addChild(m_templateMenu, 10);
        buildUI();
        return true;
    }

    void onPreviousPage(CCObject*) {
        if (m_page <= 0) return;
        --m_page;
        refresh();
    }

    void onNextPage(CCObject*) {
        int pages = static_cast<int>((m_items.size() + PAGE_SIZE - 1) / PAGE_SIZE);
        if (m_page + 1 >= pages) return;
        ++m_page;
        refresh();
    }

    void onExport(CCObject*) {
        if (m_selected < 0 || static_cast<size_t>(m_selected) >= m_items.size()) {
            FLAlertLayer::create("Export Template", "Select a template first.", "OK")->show();
            return;
        }
        file::FilePickOptions options;
        options.filters.push_back({"GD+ Template", {"gdpt"}});
        Ref<DecoTemplatesPopup> self(this);
        auto index = static_cast<size_t>(m_selected);
        async::spawn(file::pick(file::PickMode::SaveFile, std::move(options)),
            [self, index](file::PickResult result) {
                if (!self) return;
                if (!result) {
                    Notification::create("Could not open the file picker.", NotificationIcon::Warning)->show();
                    return;
                }
                auto picked = result.unwrap();
                if (!picked) return;
                std::string message;
                bool ok = gdplus::templates::exportFile(index, *picked, message);
                Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Warning)->show();
            }
        );
    }

    void onUpload(CCObject*) {
        file::FilePickOptions options;
        options.filters.push_back({"GD+ Template", {"gdpt"}});
        Ref<DecoTemplatesPopup> self(this);
        async::spawn(file::pick(file::PickMode::OpenFile, std::move(options)),
            [self](file::PickResult result) {
                if (!self) return;
                if (!result) {
                    Notification::create("Could not open the file picker.", NotificationIcon::Warning)->show();
                    return;
                }
                auto picked = result.unwrap();
                if (!picked) return;
                std::string message;
                bool ok = gdplus::templates::importFile(*picked, message);
                Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Warning)->show();
                if (ok) {
                    auto count = static_cast<int>(gdplus::templates::load().size());
                    self->m_selected = count - 1;
                    self->m_page = std::max(0, self->m_selected / PAGE_SIZE);
                }
                self->refresh();
            }
        );
    }

    void onSelect(CCObject* sender) {
        int index = static_cast<CCNode*>(sender)->getTag();
        if (index < 0 || static_cast<size_t>(index) >= m_items.size()) return;
        m_selected = index;
        refresh();
    }

    void onPlace(CCObject*) {
        if (m_selected < 0 || static_cast<size_t>(m_selected) >= m_items.size()) {
            FLAlertLayer::create("Deco Templates", "Select a template first.", "OK")->show();
            return;
        }
        std::string message;
        bool ok = gdplus::templates::place(m_ui, m_items[static_cast<size_t>(m_selected)], message);
        Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Warning)->show();
    }

    void onAdd(CCObject*) {
        std::string message;
        auto name = m_nameInput ? std::string(m_nameInput->getString()) : std::string();
        if (!gdplus::templates::saveSelection(m_ui, message, name)) {
            FLAlertLayer::create("Deco Templates", message, "OK")->show();
            return;
        }
        Notification::create(message, NotificationIcon::Success)->show();
        m_items = gdplus::templates::load();
        m_selected = static_cast<int>(m_items.size()) - 1;
        m_page = std::max(0, m_selected / PAGE_SIZE);
        refresh();
    }

    void onRename(CCObject*) {
        if (m_selected < 0) {
            FLAlertLayer::create("Deco Templates", "Select a template first.", "OK")->show();
            return;
        }
        auto name = m_nameInput ? m_nameInput->getString() : "";
        std::string message;
        if (!gdplus::templates::rename(static_cast<size_t>(m_selected), name, message)) {
            FLAlertLayer::create("Rename Template", message, "OK")->show();
            return;
        }
        Notification::create(message, NotificationIcon::Success)->show();
        refresh();
    }

    void onDelete(CCObject*) {
        if (m_selected < 0) {
            FLAlertLayer::create("Deco Templates", "Select a template first.", "OK")->show();
            return;
        }
        auto index = static_cast<size_t>(m_selected);
        auto name = m_items[index].name;
        createQuickPopup(
            "Delete Template",
            "Delete '" + name + "'? This cannot be undone.",
            "Cancel", "Delete",
            [this, index](auto, bool confirmed) {
                if (!confirmed) return;
                std::string message;
                bool ok = gdplus::templates::erase(index, message);
                if (ok) m_selected = -1;
                Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Warning)->show();
                refresh();
            }
        );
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
            ButtonSprite::create("Templates", "goldFont.fnt", "GJ_button_02.png", 0.42f),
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
                position = ccp(world.x + music->getScaledContentWidth() * 0.5f + 22.f, world.y);
            }
        }
        menu->setPosition(position);
        return true;
    }
    void onGDPlusTemplates(CCObject*) {
        if (auto popup = DecoTemplatesPopup::create(this)) popup->show();
    }
};
