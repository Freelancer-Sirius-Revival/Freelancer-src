// group_message_names.h -- The names of the group messages in the logs of the probe and of
// second_player.exe: BaseGroupMessage::Type (src/include/Server/GroupChat.h) in lower case.

#pragma once

inline const char* GroupMessageName(unsigned int type) {
    static const char* const NAMES[] = {
        "invite", "leave", "join", "invite_sent", "invite_received", "joined_group", "member_joined",
        "member_removed_from_group", "member_left", "cannot_invite_self", "group_full", "already_in_your_group",
        "cannot_join_own_group", "not_invited", "already_member", "join_failed_mission", "group_now_full",
        nullptr, "not_in_group", nullptr, "player_died",
    };
    const char* const name = type < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[type] : nullptr;
    return name != nullptr ? name : "unknown";
}
