#pragma once

#include <array>
#include <string>
#include <string_view>

namespace gdplus {

enum class FeatureStatus {
    Available,
    InProgress,
    Planned
};

struct FeatureInfo {
    std::string_view name;
    FeatureStatus status;
    std::string_view description;
};

inline constexpr std::array<FeatureInfo, 9> FEATURES{{
    {"GD+ Hub", FeatureStatus::InProgress, "Main-menu entry point and feature directory."},
    {"Friends", FeatureStatus::Planned, "Friend profiles, presence, requests, and activity."},
    {"Parties", FeatureStatus::Planned, "Create parties, invite friends, and group chat."},
    {"Party Voice", FeatureStatus::Planned, "Optional mobile voice with mute and permission controls."},
    {"Race", FeatureStatus::Planned, "Rooms, matchmaking, live progress, and race results."},
    {"Watch", FeatureStatus::Planned, "Creator videos, clips, playlists, and live streams."},
    {"Editor Collab", FeatureStatus::Planned, "Shared editing sessions with roles and version history."},
    {"Deco Templates", FeatureStatus::InProgress, "Save selected objects, preview templates, and place them again."},
    {"Notifications", FeatureStatus::Planned, "Invites, friend activity, race alerts, and live updates."}
}};

constexpr std::string_view statusLabel(FeatureStatus status) {
    switch (status) {
        case FeatureStatus::Available: return "AVAILABLE";
        case FeatureStatus::InProgress: return "IN PROGRESS";
        case FeatureStatus::Planned: return "PLANNED";
    }
    return "PLANNED";
}

inline std::string makeHubSummary() {
    std::string result = "Your Geometry Dash social + creator hub.\n";
    result += "Features are being implemented in stages; planned items are not live yet.\n\n";

    for (const auto& feature : FEATURES) {
        result += "[";
        result += statusLabel(feature.status);
        result += "] ";
        result += feature.name;
        result += "\n";
        result += feature.description;
        result += "\n\n";
    }

    result += "Current build: main-menu GD+ entry point.";
    return result;
}

} // namespace gdplus
