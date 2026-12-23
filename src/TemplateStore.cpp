#include "TemplateStore.hpp"

#include <Geode/binding/GameObject.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <utility>
#include <chrono>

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
    return safeName(item.name) + "^" +
        fmt::format("{:.3f},{:.3f}^{}^{}", item.centerX, item.centerY, item.objects, item.thumbnailPath);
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

// Capture the selected editor objects themselves into a small PNG. Positions and
// scales are temporarily normalized for the off-screen render, then restored.
std::string captureThumbnail(std::vector<GameObject*> const& objects, float cx, float cy,
                             float minX, float maxX, float minY, float maxY) {
    if (objects.empty()) return {};
    auto render = CCRenderTexture::create(128, 64, kCCTexture2DPixelFormat_RGBA8888, 0);
    if (!render) return {};

    float spanX = std::max(1.f, maxX - minX);
    float spanY = std::max(1.f, maxY - minY);
    float fit = std::min(92.f / (spanX + 36.f), 42.f / (spanY + 36.f));
    fit = std::clamp(fit, 0.08f, 1.0f);

    struct OriginalTransform { GameObject* object; CCPoint position; float scaleX; float scaleY; };
    std::vector<OriginalTransform> originals;
    originals.reserve(objects.size());

    render->beginWithClear(0.055f, 0.055f, 0.075f, 1.f);
    for (auto obj : objects) {
        if (!obj) continue;
        auto pos = obj->getPosition();
        originals.push_back({obj, pos, obj->getScaleX(), obj->getScaleY()});
        obj->setPosition({
            64.f + (pos.x - cx) * fit,
            32.f + (pos.y - cy) * fit
        });
        obj->setScaleX(obj->getScaleX() * fit);
        obj->setScaleY(obj->getScaleY() * fit);
        obj->visit();
    }
    for (auto const& original : originals) {
        original.object->setPosition(original.position);
        original.object->setScaleX(original.scaleX);
        original.object->setScaleY(original.scaleY);
    }
    render->end();

    auto dir = (Mod::get()->getSaveDir() / "template-thumbnails").toStdPath().unwrapOrDefault();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return {};
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto path = dir / fmt::format("template-{}.png", stamp);
    if (!render->saveToFile(path.string().c_str(), kCCImageFormatPNG)) return {};
    return path.string();
}
} // namespace

std::vector<Item> load() {
    std::vector<Item> items;
    auto raw = Mod::get()->getSavedValue<std::string>(kSaveKey, "");
    for (auto const& line : split(raw, '\n')) {
        auto halves = split(line, '^');
        if (halves.size() != 3 && halves.size() != 4) continue;
        auto center = split(halves[1], ',');
        if (center.size() != 2 || halves[2].empty()) continue;
        Item item;
        item.name = halves[0];
        item.centerX = number(center[0]);
        item.centerY = number(center[1]);
        item.objects = halves[2];
        if (halves.size() == 4) item.thumbnailPath = halves[3];
        items.push_back(std::move(item));
    }
    return items;
}

bool saveSelection(EditorUI* ui, std::string& message, std::string const& name) {
    if (!ui) { message = "Editor is not ready."; return false; }
    auto existing = load();
    if (existing.size() >= 120) { message = "Your template library is full (120 templates)."; return false; }
    auto selected = ui->getSelectedObjects();
    if (!selected || selected->count() == 0) {
        message = "Select the objects you want to save, then tap + again.";
        return false;
    }
    std::vector<GameObject*> objects;
    for (auto obj : CCArrayExt<GameObject*>(selected)) if (obj) objects.push_back(obj);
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
    item.name = safeName(name.empty() ? "Template " + std::to_string(load().size() + 1) : name);
    if (item.name.size() > 32) item.name.resize(32);
    for (auto obj : objects) item.objects += serializeObject(obj, ui->m_editorLayer, item.centerX, item.centerY);
    item.thumbnailPath = captureThumbnail(objects, item.centerX, item.centerY, minX, maxX, minY, maxY);

    auto raw = Mod::get()->getSavedValue<std::string>(kSaveKey, "");
    if (!raw.empty()) raw += "\n";
    raw += encode(item);
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = fmt::format("Saved {} ({} objects).", item.name, objects.size());
    if (item.thumbnailPath.empty()) message += " Preview capture was unavailable on this device.";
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
        if (!raw.empty()) raw += "\n";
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
        if (!raw.empty()) raw += "\n";
        raw += encode(item);
    }
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = "Deleted " + removed + ".";
    return true;
}


bool importFile(asp::fs::Path const& path, std::string& message) {
    auto contents = file::readString(path);
    if (!contents) {
        message = "Could not read that template file.";
        return false;
    }
    if (contents.unwrap().size() > 1700000) {
        message = "That template file is too large.";
        return false;
    }

    std::stringstream stream(contents.unwrap());
    std::string magic, name, center, objects;
    std::getline(stream, magic);
    std::getline(stream, name);
    std::getline(stream, center);
    std::getline(stream, objects);
    auto stripCR = [](std::string& value) { if (!value.empty() && value.back() == '\r') value.pop_back(); };
    stripCR(magic); stripCR(name); stripCR(center);
    if (magic != "GDPLUS_TEMPLATE_V1" || objects.empty()) {
        message = "Invalid GD+ template file. Choose a .gdpt file exported by GD+.";
        return false;
    }
    auto coordinates = split(center, ',');
    if (coordinates.size() != 2) {
        message = "The template has invalid placement coordinates.";
        return false;
    }
    auto items = load();
    if (items.size() >= 120) {
        message = "Your template library is full (120 templates).";
        return false;
    }
    Item item;
    item.name = safeName(name);
    if (item.name.size() > 32) item.name.resize(32);
    item.centerX = number(coordinates[0]);
    item.centerY = number(coordinates[1]);
    item.objects = std::move(objects);
    // Imported files are portable; local thumbnail paths from another device
    // are deliberately not trusted or reused.
    items.push_back(std::move(item));

    std::string raw;
    for (auto const& entry : items) {
        if (!raw.empty()) raw += "\n";
        raw += encode(entry);
    }
    Mod::get()->setSavedValue<std::string>(kSaveKey, raw);
    message = fmt::format("Imported {}.", items.back().name);
    return true;
}


bool exportFile(size_t index, asp::fs::Path const& path, std::string& message) {
    auto items = load();
    if (index >= items.size()) {
        message = "Select a template first.";
        return false;
    }
    auto const& item = items[index];
    auto contents = fmt::format("GDPLUS_TEMPLATE_V1\n{}\n{:.3f},{:.3f}\n{}",
        safeName(item.name), item.centerX, item.centerY, item.objects);
    auto written = file::writeStringSafe(path, contents);
    if (!written) {
        message = "Could not save the template file.";
        return false;
    }
    message = "Exported " + item.name + ".";
    return true;
}

} // namespace gdplus::templates
