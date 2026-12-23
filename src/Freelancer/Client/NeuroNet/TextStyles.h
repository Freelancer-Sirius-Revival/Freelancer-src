// The ids of the text styles of the chat, the NeuroNet windows and the menu pages.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#pragma once

#include "Server/IServerTypes.h"

// TEXT_STYLE_PAGE_LABEL and TEXT_STYLE_PAGE_PROMPT are not registered.
enum TextStyle : unsigned short
{
    // Server details and the message of the day.
    TEXT_STYLE_PAGE_BODY = 0x76ec,
    // Labels and short values of the menu pages.
    TEXT_STYLE_PAGE_LABEL = 0x5724,
    // Subtitles of the server list and prompts of the menu pages.
    TEXT_STYLE_PAGE_PROMPT = 0xc9b7,
    TEXT_STYLE_CHAT_SYSTEM = ChatStyle::SYSTEM,      // also the group channel in the channel list
    TEXT_STYLE_CHAT_LOCAL = ChatStyle::LOCAL,
    TEXT_STYLE_CHAT_GROUP = ChatStyle::GROUP,
    TEXT_STYLE_CHAT_UNIVERSE = ChatStyle::UNIVERSE,
    TEXT_STYLE_CHAT_CONSOLE = 0x73f7,
    TEXT_STYLE_CHAT_PLAYER = ChatStyle::PLAYER,
    TEXT_STYLE_NOTICE = ChatStyle::NOTICE,
    TEXT_STYLE_PLAYER_NAME = 0xd5ec,     // in invitations and in chat from the server
    TEXT_STYLE_BODY = 0x9ca4,            // info cards and panels, in the HUD colour
    TEXT_STYLE_BODY_HIGHLIGHT = 0x3d0a,   // the same in amber
    TEXT_STYLE_CARD_TITLE = 0xf64,        // the title of an info card, in the HUD colour
    TEXT_STYLE_SCREEN_TITLE = 0x1df5,     // the title of a menu page
    TEXT_STYLE_SCREEN_SUBTITLE = 0x43e0,
    TEXT_STYLE_BUTTON = 0x828b,
    TEXT_STYLE_COLUMN_HEADER = 0xd824,
    TEXT_STYLE_COLUMN_HEADER_SORTED = 0xd190,
    TEXT_STYLE_ROW = 0x69f5,             // a row of a list
    TEXT_STYLE_ROW_SELECTED = 0x3343,
    TEXT_STYLE_ROW_DETAIL = 0x5203,       // the second row of a player in the chat panel
    TEXT_STYLE_ROW_DETAIL_SELECTED = 0x3dbc,
    TEXT_STYLE_DISABLED = 0xbb80,
    TEXT_STYLE_LIST = 0x4433,            // centred
};
