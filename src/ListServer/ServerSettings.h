// The list server's settings, from listserver.ini beside the program and from the command line.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include <windows.h>

struct ServerSettings
{
    char INIPath[MAX_PATH];
    char BindAddress[64];               // dotted IPv4 address; empty for every IPv4 adapter
    char LogFile[MAX_PATH];             // empty: the console only

    unsigned long Port;                 // UDP
    bool SignedSession;                 // DirectPlay's fast signing
    unsigned long MaxLogMegabytes;      // size at which the log file is renamed to .old

    // Per source address.
    unsigned long MaxConnectionsPerAddress;
    unsigned long MaxEntriesPerAddress;
    unsigned long IdentityHoldSeconds;  // time a server identity stays with its address; 0: off

    // Per connection.
    unsigned long HandshakeSeconds;     // from the connect to the end of the key exchange
    unsigned long IdleSeconds;          // without a message, for connections without an entry
    unsigned long MaxMessageBytes;      // with its NUL
    unsigned long WindowSeconds;        // the period of the two limits below
    unsigned long MaxMessagesPerWindow;
    unsigned long MaxPagesPerWindow;
    unsigned long MaxProperties;        // of one host entry
    unsigned long MaxPropertyChars;     // UTF-16 characters of one value
    unsigned long MaxSendQueueBytes;    // waiting in DirectPlay for one connection

    // In total.
    unsigned long MaxConnections;
    unsigned long MaxEntries;
    unsigned long MaxQueuedBytes;       // received messages waiting for the main thread

    unsigned long MaxRowsPerPage;
    unsigned long MaxPageBytes;
};

// False after a message: an unknown argument, or an ini path that is too long or names no file.
bool LoadSettings(int argCount, char** args, ServerSettings* settings);

void LogSettings(const ServerSettings& settings);
