// ServerStringID: the ids of the serverresources.dll strings that FLServer loads by number.
//
// The names are made from the English text, which the comment on each line gives.
//
// Decomp-only: no retail counterpart.

#pragma once

enum ServerStringID : unsigned int
{
    IDS_LIST_SERVER_CONNECTING = 0xf008,      // "Connecting to list server..."
    IDS_LIST_SERVER_CONNECT_FAILED = 0xf009,  // "Failed to make connection to list server..."
    IDS_LIST_SERVER_CONNECTION_LOST = 0xf00a, // "Lost connection to list server..."
    IDS_LIST_SERVER_CONNECTED = 0xf00b,       // "Established connection to list server..."
    IDS_LIST_SERVER_SENDING_INFO = 0xf00c,    // "Sending game information to list server..."
    IDS_FREELANCER_SERVER = 0xf00d,           // "Freelancer Server"
    IDS_LOADING_INITIAL_DATA = 0xf00e,        // "Loading initial data..."
    IDS_STARTING_LOGIC_THREAD = 0xf00f,       // "Starting logic thread..."
    IDS_SERVER_RUNNING = 0xf011,              // "Server running, ready for log in."
    IDS_LOAD_MSEC_FORMAT = 0xf012,            // "%d msec"
    IDS_STATS_HEADING_STATISTIC = 0xf013,     // "Statistic"
    IDS_STATS_HEADING_CURRENT_VALUE = 0xf014, // "Current Value"
    IDS_STATS_PLAYER_COUNT = 0xf015,          // "Player Count" (the first of the statistic row labels)
    IDS_LOADING_MARQUEE = 0xf01e,             // "LOADING........................"
    IDS_SERVER_VERSION_FORMAT = 0xf027,       // "%s Version %d.%d Build %d"
    IDS_BANDWIDTH_FORMAT = 0xf028,            // "%.2f kbi, %.2f kbo"
    IDS_CONNECTS_FORMAT = 0xf029,             // "Connects: %02d"
    IDS_THROUGHPUT_FORMAT = 0xf02a,           // "%03.2f kbp/s"
    IDS_PACKETS_OUT_FORMAT = 0xf02b,          // "PktOut: %05d"
    IDS_PACKETS_IN_FORMAT = 0xf02c,           // "PktIn: %05d"
    IDS_LEGAL_NOTICE = 0xf02d,                // "You acknowledge and agree that Microsoft has no control ..."
};
