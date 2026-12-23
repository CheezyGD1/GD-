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
    {"GD+ Hub", FeatureStatus::InProgress, "Native hub popup navigates to Friends, Social, and Race; Watch and Creator sections remain unfinished."},
    {"Friends", FeatureStatus::InProgress, "Native friend list, online presence, friend requests, and shareable GD+ IDs; search and profiles remain unfinished."},
    {"Parties", FeatureStatus::InProgress, "Native party screen supports creation, invite acceptance/decline, friend invites, leaving, stored text chat, and a member roster with online status; owner role changes and permission-checked member removal are enforced by the service."},
    {"Party Voice", FeatureStatus::Planned, "Optional mobile voice with mute and permission controls."},
    {"Race", FeatureStatus::InProgress, "Online rooms, quick match, lobby level selection, progress updates, finish order, and race HUD are implemented; launch synchronization and full lobby controls remain."},
    {"Watch", FeatureStatus::Planned, "Creator videos, clips, playlists, and live streams."},
    {"Editor Collab", FeatureStatus::Planned, "Shared editing sessions with roles and version history."},
    {"Deco Templates", FeatureStatus::InProgress, "Save selected objects, preview templates, and place them again."},
    {"Notifications", FeatureStatus::InProgress, "Native inbox lists notifications and marks unread items as read; broader event coverage and preferences remain."}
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

    result += "Current build: separate GD+ and Race main-menu entries.";
    return result;
}

inline std::string makeRaceSummary() {
    std::string result = "COMPETE WITH FRIENDS OR FIND A RACE.\n\n";
    result += "QUICK MATCH\n";
    result += "Find or create an online race room using the GD+ service.\n\n";
    result += "CREATE ROOM\n";
    result += "Create an online room for up to eight racers; advanced privacy and invite-code controls remain planned.\n\n";
    result += "FRIENDS\n";
    result += "Challenge a friend or join their race when Friends and Parties are connected.\n\n";
    result += "LEADERBOARDS\n";
    result += "Season rankings, personal records, and race history are planned.\n\n";
    result += "Online race service and in-game progress HUD are present; automatic synchronized level launch is not finished.";
    return result;
}

} // namespace gdplus
