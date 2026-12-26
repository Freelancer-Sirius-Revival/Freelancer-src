// The fuses: CFuse, CFuseAction and FuseDB.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

#include "FLIDMaker.h"
#include "FixedString.h"

#include <list>
#include <map>
#include <string>
#include <vector>

// Exported by Common.dll (Fuse.cpp). This must come before the first use of the class. The elements
// are sub-object ids.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<unsigned short>;
#endif

class INIReader;

// Common.dll has only the base classes and the list of the fuse files. The client and the server
// each read the files, with their own subclasses of CFuseAction.

// One burn of a fuse. Lower to Upper is the burned part of the lifetime, 0 to 1. It grows in both
// directions.
struct FuseBurn
{
    WorldObjectID SourceID;
    unsigned short SubObjID;
    float IgniteT;           // the trigger time it was lit at
    float Lower;
    float Upper;
};

// An action of a fuse at a trigger time or at a random time in a range.
class COMMON_API CFuseAction  // retail: FuseAction
{
public:
    CFuseAction();
    virtual ~CFuseAction();

    // A new action of the same class with the same trigger times. The caller owns it.
    virtual CFuseAction* Clone() const = 0;
    // Reads the section. Each override calls ReadFuseActionValue first for every key.
    virtual bool Read(INIReader& reader) = 0;

    virtual int Load();
    virtual int UnLoad();

    virtual bool IsTriggered() const;
    virtual bool IsTriggered(unsigned short subObjID) const;
    virtual void Trigger(WorldObjectID sourceID, unsigned short subObjID);
    // IsTriggered() stays true.
    virtual void UnTrigger(unsigned short subObjID);

    virtual bool ShouldRandomize() const;
    // Replaces the range by a time in it.
    virtual float Randomize();

    float GetTriggerTime() const;

protected:
    virtual void CopyArchProperties(const CFuseAction& other);
    bool ReadFuseActionValue(INIReader& reader);

    float m_AtT;
    float m_AtTEnd;
    int m_RefCount;
    bool m_Triggered;
    std::vector<unsigned short> m_TriggeredSubObjs;
};

// The lifetime of a fuse without a "lifetime" key, and the value that keeps the lifetime when the
// fuse is lit.
constexpr float FUSE_NO_LIFETIME = -1.0f;
constexpr float FUSE_KEEP_LIFETIME = -1.0f;

// A fuse with its actions, which it owns, and its burns.
class COMMON_API CFuse  // retail: Fuse
{
public:
    CFuse(const IDString& nickname = IDString{CreateID("")}, float lifetime = FUSE_NO_LIFETIME);
    // The copy gets its own actions and no burns.
    CFuse(const CFuse& other);
    virtual ~CFuse();

    virtual void FreeActions();

    CFuse& operator=(const CFuse&) = delete;

    void Load() const;
    void UnLoad() const;

    // False if subObjID already has a burn from this time.
    bool IgniteAt(WorldObjectID sourceID, unsigned short subObjID, float atT);
    void Burn(float dt);
    // Removes the burn and undoes its actions.
    bool UnBurn(unsigned short subObjID, float atT);

    void RandomizeActions();
    bool OverrideLifetime(float newLifetime);

    bool IsBurning() const;
    // True if one burn covers the whole lifetime.
    bool IsSpent() const;
    // t is a part of the lifetime, 0 to 1.
    bool IsSpentAt(float t) const;

    bool IsDeathFuse() const { return m_DeathFuse; }
    float Lifetime() const { return m_LifetimeSec; }
    int ActionCount() const { return (int)m_Actions.size(); }
    const IDString& Name() const { return m_Nickname; }

protected:
    bool ReadFuseValues(INIReader& reader);

    IDString m_Nickname;
    float m_LifetimeSec;
    bool m_DeathFuse;
    std::multimap<float, CFuseAction*> m_Actions;
    bool m_NeedsRandomize;
    std::list<FuseBurn> m_Burns;
};

// The paths of the fuse files.
class COMMON_API FuseDB
{
public:
    static void __cdecl AddFuseINIFile(const char* path);
    static void __cdecl Shutdown();

protected:
    static std::list<FixedString<260>> s_FuseINIFiles;  // retail: m_FuseINIFiles
};
