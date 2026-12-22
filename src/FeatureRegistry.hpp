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
    {"Race", FeatureStatus::InProgress, "Separate main-menu Race entry and first screen; online rooms and matchmaking still need backend services."},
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

    result += "Current build: separate GD+ and Race main-menu entries.";
    return result;
}

inline std::string makeRaceSummary() {
    std::string result = "COMPETE WITH FRIENDS OR FIND A RACE.\n\n";
    result += "QUICK MATCH\n";
    result += "Find an open race room. Online matchmaking is not connected yet.\n\n";
    result += "CREATE ROOM\n";
    result += "Private and public rooms with invite codes are planned; room hosting needs the GD+ backend.\n\n";
    result += "FRIENDS\n";
    result += "Challenge a friend or join their race when Friends and Parties are connected.\n\n";
    result += "LEADERBOARDS\n";
    result += "Season rankings, personal records, and race history are planned.\n\n";
    result += "Race tab shell is in place; no online race is being simulated or falsely marked as live.";
    return result;
}

} // namespace gdplus
