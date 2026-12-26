// The table of interface\KnowledgeMap.ini: a text that the player reads, such as a mission offer or
// a news item, makes the places and factions known that the table lists for it.
//
// Retail: freelancer.exe.

#pragma once

// [KnowledgeMapTable] has lines "map = string id, nickname, visit flags". A string id can have
// several lines.

#include <forward_list>
#include <map>

struct FmtStr;

struct KnowledgeMapLink
{
    unsigned ID;
    unsigned char Flags;
};

// The first line of a string id and the others.
struct KnowledgeMapEntry
{
    unsigned ID;
    unsigned char Flags;
    std::forward_list<KnowledgeMapLink> More; // in reverse order of the file
};

struct KnowledgeMap
{
    void Load();
    // Adds the visit flags of every line of key and tells the server.
    void MarkKnown(unsigned key);
    // Finds the first line for the text itself or for its first string, system, base or faction
    // that has one.
    bool Resolve(const FmtStr* text, unsigned* outID, unsigned char* outFlags);

    std::map<unsigned, KnowledgeMapEntry> Entries;
};

extern KnowledgeMap* g_KnowledgeMap;

void KnowledgeMapCreate();
void KnowledgeMapDestroy();
void KnowledgeMapReveal(unsigned key);
// Makes everything known that text names, including nested texts.
void KnowledgeMapRevealFmtStr(const FmtStr* text);
bool KnowledgeMapLookupFmtStr(const FmtStr* text, unsigned* outID, unsigned char* outFlags);
