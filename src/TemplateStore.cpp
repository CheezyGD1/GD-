#include "TemplateStore.hpp"

#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>

using namespace geode::prelude;

namespace gdplus::templates {
namespace {
constexpr char const* kSaveKey = "deco-template-library-v1";

std::vector<std::string> split(std::string const& value, char delim) {
    std::vector<std::string> out;
    std::stringstream stream(value);
    std::string part;
    while (std::getline(stream, part, delim)) out.push_back(part);
    return out;
}
float number(std::string const& value) {
    try { return std::stof(value); } catch (...) { return 0.f; }
}
std::string safeName(std::string value) {
    for (auto& ch : value) if (ch == '^' || ch == '\n' || ch == '\r') ch = ' ';
    return value.empty() ? "Template" : value;
}
std::string encode(Item const& item) {
    return safeName(item.name) + "^" + fmt::format("{:.3f},{:.3f}^{}", item.centerX, item.centerY, item.objects);
}
std::string shiftCoordinate(std::string value, int key, float offset) {
    auto marker = fmt::format(",{},", key);
    auto pos = value.find(marker);
    if (pos == std::string::npos) return value;
    auto begin = pos + marker.size();
    auto finish = value.find(',', begin);
    if (finish == std::string::npos) finish = value.size();
    float original = number(value.substr(begin, finish - begin));
    value.replace(begin, finish - begin, fmt::format("{:.3f}", original + offset));
    return value;
}
std::string serializeObject(GameObject* obj, LevelEditorLayer* layer, float cx, float cy) {
    auto value = obj->getSaveString(layer);
    value = shiftCoordinate(std::move(value), 2, -cx);
    value = shiftCoordinate(std::move(value), 3, -cy);
    return value + ";";
}
} // namespace

std::vector<Item> load() {
    std::vector<Item> items;
    auto raw = Mod::get()->getSavedValue<std::string>(kSaveKey, "");
    for (auto const& line : split(raw, '\n')) {
        auto halves = split(line, '^');
        if (halves.size() != 3) continue;
        auto center = split(halves[1], ',');
        if (center.size() != 2 || halves[2].empty()) continue;
        items.push_back({halves[0], halves[2], number(center[0]), number(center[1])});
    }
    return items;
}

bool saveSelection(EditorUI* ui, std::string& message) {
    if (!ui) { message = "Editor is not ready."; return false; }
    auto selected = ui->getSelectedObjects();
    if (!selected || selected->count() == 0) {
        message = "Select the objects you want to save, then tap + again.";
        return false;
    }
    std::vector<GameObject*> objects;
    for (auto obj : CCArrayExt<GameObject*>(selected)) if (obj) objects.push_back(obj);\n    if (objects.empty() && ui->m_selectedObject) objects.push_back(ui->m_selectedObject);
    if (objects.empty()) { message = "No valid objects are selected."; return false; }

    auto first = objects.front()->getPosition();
    float minX = first.x, maxX = first.x, minY = first.y, maxY = first.y;
    for (auto obj : objects) {
        auto p = obj->getPosition();
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
    }
    Item item;
    item.centerX = (minX + maxX) * 0.5f;
    item.centerY = (minY + maxY) * 0.5f;
    item.name = "Template " + std::to_string(load().size() + 1);
    for (auto obj : objects) item.objects += serializeObject(obj, ui->m_editorLayer, item.centerX, item.centerY);

    auto raw = Mod::get()->getSavedValue<std::string>(kSaveKey, "");
    if (!raw.empty()) raw += "\n";
    raw += encode(item);
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = fmt::format("Saved {} ({} objects).", item.name, objects.size());
    return true;
}

bool place(EditorUI* ui, Item const& item, std::string& message) {
    if (!ui || !ui->m_editorLayer) { message = "Open a level in the editor first."; return false; }
    auto layer = ui->m_editorLayer;
    float targetX = 0.f, targetY = 0.f;
    auto selected = ui->getSelectedObjects();
    if (selected && selected->count() > 0) {
        int count = 0;
        for (auto obj : CCArrayExt<GameObject*>(selected)) {
            if (!obj) continue;
            auto p = obj->getPosition();
            targetX += p.x; targetY += p.y; ++count;
        }
        if (count > 0) { targetX /= count; targetY /= count; }
    } else {
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto center = layer->convertToNodeSpace(ccp(win.width * 0.5f, win.height * 0.5f));
        targetX = center.x; targetY = center.y;
    }

    std::string translated;
    std::stringstream stream(item.objects);
    std::string object;
    while (std::getline(stream, object, ';')) {
        if (object.empty()) continue;
        auto p2 = object.find(",2,");
        if (p2 == std::string::npos) continue;
        auto xStart = p2 + 3;
        auto xEnd = object.find(',', xStart);
        if (xEnd == std::string::npos) continue;
        auto p3 = object.find(",3,", xEnd);
        if (p3 == std::string::npos) continue;
        auto yStart = p3 + 3;
        auto yEnd = object.find(',', yStart);
        if (yEnd == std::string::npos) yEnd = object.size();
        float x = number(object.substr(xStart, xEnd - xStart)) + targetX;
        float y = number(object.substr(yStart, yEnd - yStart)) + targetY;
        translated += object.substr(0, xStart) + fmt::format("{:.3f}", x)
            + object.substr(xEnd, yStart - xEnd) + fmt::format("{:.3f}", y)
            + object.substr(yEnd) + ";";
    }
    if (translated.empty()) { message = "This template contains no usable objects."; return false; }

    auto created = layer->createObjectsFromString(translated, false, true);
    if (!created || created->count() == 0) {
        message = "Geometry Dash could not place this template.";
        return false;
    }
    message = fmt::format("Placed {} objects from {}.", created->count(), item.name);
    return true;
}

bool rename(size_t index, std::string const& name, std::string& message) {
    auto items = load();
    if (index >= items.size()) { message = "That template no longer exists."; return false; }
    auto clean = safeName(name);
    if (clean.empty() || clean.size() > 32) { message = "Use a name between 1 and 32 characters."; return false; }
    items[index].name = clean;
    std::string raw;
    for (auto const& item : items) {
        if (!raw.empty()) raw += "\\n";
        raw += encode(item);
    }
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = "Renamed template to " + clean + ".";
    return true;
}

bool erase(size_t index, std::string& message) {
    auto items = load();
    if (index >= items.size()) { message = "That template no longer exists."; return false; }
    auto removed = items[index].name;
    items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
    std::string raw;
    for (auto const& item : items) {
        if (!raw.empty()) raw += "\\n";
        raw += encode(item);
    }
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = "Deleted " + removed + ".";
    return true;
}

} // namespace gdplus::templates
