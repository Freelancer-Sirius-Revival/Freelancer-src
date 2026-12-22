// The control messages of player groups.
//
// Retail: Server.dll (the type name from the export CPlayerGroup::SendGroup), Freelancer.exe.

#pragma once

// The first dword of a group message {type, player}, which is sent as FLPACKET_COMMON_CHAT_MSG to
// or from ChatAddress::GROUP_CONTROL. The client sends INVITE, LEAVE and JOIN; an INVITE, LEAVE
// or JOIN that arrives at the client is an error. The server sends the others, and the client
// prints a chat line for each.
namespace BaseGroupMessage
{
    enum Type
    {
        INVITE = 0,                     // client -> server: invite the player
        LEAVE = 1,                      // client -> server: leave the group (own id)
        JOIN = 2,                       // client -> server: accept the invitation of the player
        INVITE_SENT = 3,                // to the inviting player
        INVITE_RECEIVED = 4,            // to the invited player; the client queues it as a request
        JOINED_GROUP = 5,               // to the new member
        MEMBER_JOINED = 6,              // to every member
        MEMBER_REMOVED_FROM_GROUP = 7,  // to the removed player
        MEMBER_LEFT = 8,                // to the other members
        CANNOT_INVITE_SELF = 9,
        GROUP_FULL = 0xa,
        ALREADY_IN_YOUR_GROUP = 0xb,
        CANNOT_JOIN_OWN_GROUP = 0xc,
        NOT_INVITED = 0xd,
        ALREADY_MEMBER = 0xe,
        JOIN_FAILED_MISSION = 0xf,      // the other player has a group mission; with the receiver's own id
                                        // the client shows "abort mission"
        GROUP_NOW_FULL = 0x10,
        NOT_IN_GROUP = 0x12,
        PLAYER_DIED = 0x14,             // to every player
    };
}
