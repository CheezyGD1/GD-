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
    {"GD+ Hub", FeatureStatus::InProgress, "Native hub now opens Friends, Social, Race, Watch, and Editor Collab."},
    {"Friends", FeatureStatus::InProgress, "Native friend list, online presence, friend requests, shareable GD+ IDs, profile viewing, status messages, and public/friends/private profile visibility; join-friend game navigation remains."},
    {"Parties", FeatureStatus::InProgress, "Native party screen supports creation, invite acceptance/decline, friend invites, leaving, stored text chat, a member roster, and owner controls to promote, demote, or remove members."},
    {"Party Voice", FeatureStatus::Planned, "Optional mobile voice with mute and permission controls."},
    {"Race", FeatureStatus::InProgress, "Online rooms, friend invitations, quick match, lobby level selection, progress updates, finish order, race HUD, and personal history/stats; automatic synchronized level launch and invite inbox UI remain unfinished."},
    {"Watch", FeatureStatus::InProgress, "Native feed, search, trending, followed-creator feed, and HTTPS video-link posting; backend adds private Neon object uploads, playlists, likes, comments, saves, creator follows, and report moderation. Native binary file picker/playback remains."},
    {"Editor Collab", FeatureStatus::InProgress, "Native session manager, friend invites, roles, and ordered revisioned operation API; live Geometry Dash object synchronization and editor hooks remain."},
    {"Deco Templates", FeatureStatus::InProgress, "Save selected objects, preview templates, and place them again."},
    {"Notifications", FeatureStatus::InProgress, "Native inbox plus race, creator, editor, and party event records; preferences and push delivery remain."}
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
