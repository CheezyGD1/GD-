#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

namespace gdplus::templates {
struct Item {
    std::string name;
    std::string objects;
    std::string thumbnailPath;
    float centerX = 0.f;
    float centerY = 0.f;
};

std::vector<Item> load();
bool saveSelection(EditorUI* ui, std::string& message, std::string const& name = {});
bool place(EditorUI* ui, Item const& item, std::string& message);
bool rename(size_t index, std::string const& name, std::string& message);
bool erase(size_t index, std::string& message);
bool importFile(asp::fs::Path const& path, std::string& message);
bool exportFile(size_t index, asp::fs::Path const& path, std::string& message);
} // namespace gdplus::templates
