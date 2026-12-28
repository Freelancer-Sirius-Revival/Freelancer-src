// The animation scripts of characters. All loaded scripts are in one shared animation; a script is
// loaded when its first user acquires it.
//
// Retail: freelancer.exe, Client\gf\CharacterInfo.cpp.

#pragma once

// The files come from the `anim =` values of [Animations] in bodyparts.ini. Users pass the shared
// animation to IDeformable::Play.

#include <list>
#include <map>
#include <string>

class CostumeDescriptions;

struct CharacterScript
{
    std::string Name;         // a directory under Animation\Script
    unsigned ID = 0;          // CreateID(Name)
    int RefCount = 0;         // users; the script is loaded while there are any
    std::string const* File = nullptr;  // the file of the script, an element of m_ScriptFiles
};

class CharacterInfoDB
{
public:
    CharacterInfoDB();
    ~CharacterInfoDB();

    // Adds a user and returns the shared animation, or -1 for an unknown id. The user counts even
    // when the file does not open.
    void* AcquireScript(unsigned id);
    // Removes a user; the last one unloads the script.
    void ReleaseScript(unsigned id);
    void* AcquireScriptByName(char const* name);
    void ReleaseScriptByName(char const* name);
    // An id that is already known keeps its first file.
    void AddScript(char const* name, std::string const* file);
    // Lists the scripts of every `anim =` file without loading them.
    void Load(CostumeDescriptions const* descs);
    // Adds a user at the next FlushQueuedScripts.
    void QueueScript(char const* name);
    // Loads the queued scripts file by file, at most 256 in one call of the animation library.
    void FlushQueuedScripts();

    // Releases everything in the database.
    static void Shutdown();
    // Unloads all scripts and sets their users to 0. The list of known scripts stays.
    static void ResetScripts();

private:
    // Releases everything.
    void Clear();
    // Adds count scripts of a file to m_AnimScript. Logs a warning when the file cannot be opened.
    void AddScripts(char const* path, char const** names, int count);

    std::list<std::string> m_ScriptFiles;           // each file once
    std::map<unsigned, CharacterScript> m_Scripts; // by id
    std::list<CharacterScript*> m_Queued;
    void* m_AnimScript;                             // -1 = none

private:
    CharacterInfoDB(CharacterInfoDB const&) = delete;
    CharacterInfoDB& operator=(CharacterInfoDB const&) = delete;
};

CharacterInfoDB* GetCharacterInfoDB();
void LoadCharacterInfo();
// Loads the scripts of the `preload =` values. ResetScripts unloads them.
void PreloadCharacterScripts();
