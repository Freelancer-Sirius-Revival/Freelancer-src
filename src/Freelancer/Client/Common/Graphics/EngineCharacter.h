// Characters: a body made of the four parts of a Costume, with up to four accessories and its
// animations. The comm window and the character windows use it.
//
// Retail: freelancer.exe, cmn\EngineCharacter.h (the FDUMP file name).

#pragma once

#include "Common/CliArch.h"
#include "Common/Costume.h"
#include "MeshHolder.h"
#include "Common/Reputation.h"
#include "Common/FixedString.h"
#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "X86Math/X86Math.h"

#include <list>
#include <memory>
#include <vector>

struct IFileSystem;

// The file of one part.
struct EngineCharacterPartPath
{
    FixedString<0x80> Path;
    DeformLODDesc Source;       // Name points to Path
    int TypeID;                  // BodypartType
};

struct EngineCharacterBodyDesc
{
    // Takes the parts of the costume; an id of 0 is skipped. An id without a description gets an
    // empty path, whose load fails.
    explicit EngineCharacterBodyDesc(const Costume& source);

    // The body becomes the first part. With PART_CAPACITY parts nothing is added.
    void AddPart(int typeID, const char* path);
    // Does not change the number of parts.
    void SetPart(int index, int typeID, const char* path);
    // The last slot is lost.
    void ShiftPartsUp();
    // Null when there are no parts or the load fails.
    void* CreateDeformable();

private:
    static const int PART_CAPACITY = 8;
    DeformPartTable m_Table;
    DeformPartDesc m_Entry[PART_CAPACITY] = {};
    EngineCharacterPartPath m_Part[PART_CAPACITY];

    EngineCharacterBodyDesc(const EngineCharacterBodyDesc&) = delete;
    EngineCharacterBodyDesc& operator=(const EngineCharacterBodyDesc&) = delete;
};

// An accessory and the hardpoints that hold it.
struct EngineCharacterAccessoryLink
{
    EngineCharacterAccessoryLink();

    // Load the accessory and attach it to the bone. Returns the instance even when it could not be
    // attached.
    InstanceIndex Connect(long bone);

    FixedString<0x80> Mesh;
    FixedString<0x40> AccessoryHardpoint;
    FixedString<0x40> CharacterHardpoint;
    std::vector<Archetype::CliMaterialPathPair> MaterialPaths;

private:
    EngineCharacterAccessoryLink(const EngineCharacterAccessoryLink&) = delete;
    EngineCharacterAccessoryLink& operator=(const EngineCharacterAccessoryLink&) = delete;
};

// The loaded model with its accessories and up to four running animations.
struct EngineCharacterBody
{
    EngineCharacterBody();
    ~EngineCharacterBody();

    // Release the model and the accessories.
    void Reset();
    void StopAnimations();
    // INVALID_INSTANCE_INDEX without a model.
    long GetRootBone() const;
    Transform* GetRootTransform(Transform* out) const;
    // Advance the animations. When the last one has ended, all slots become free.
    void Advance(float dt);
    // Load the model of a costume in place of the present one. False when it cannot be loaded.
    bool Build(const Costume& key);
    // Needs a model.
    bool IsPlaybackIdle() const;
    // Start an animation of the character information. False for an empty name, when all four slots
    // are in use, or when it cannot be started.
    bool PlayAnimation(const char* name, float startTime, float blendDuration, float speed, int flags);

    static const int PLAYBACK_SLOT_FREE = -1;

    void* GetDeformable() const { return m_Deformable; }
    int GetAnimID(int index) const { return m_AnimIDs[index]; }
    int& GetMutableAnimID(int index) { return m_AnimIDs[index]; }
    const FixedString<0x80>& GetAnimName(int index) const { return m_AnimNames[index]; }
    void SetAnimName(int index, const char* name) { m_AnimNames[index] = name; }
    void SetRootTransform(const Transform& rootTransform) { m_RootTransform = rootTransform; }

private:
    static const int ACCESSORY_HOLDER_COUNT = COSTUME_ACCESSORY_CAPACITY;
    static const int PLAYBACK_SLOT_COUNT = 4;

    void* m_Deformable;                // from IDeformable
    CMeshHolder m_Accessories[ACCESSORY_HOLDER_COUNT];
    FixedString<0x80> m_AnimNames[PLAYBACK_SLOT_COUNT];        // the animation in each slot
    int m_AnimIDs[PLAYBACK_SLOT_COUNT];                    // PLAYBACK_SLOT_FREE for a free slot
    float m_AnimRate;
    Transform m_RootTransform;          // the root bone at the start of the last animation

private:
    EngineCharacterBody(const EngineCharacterBody&) = delete;
    EngineCharacterBody& operator=(const EngineCharacterBody&) = delete;
};

// The bodies by costume. They stay loaded until DeleteAll.
struct EngineCharacterCacheNode
{
    Costume CostumeKey;
    std::unique_ptr<EngineCharacterBody> Body;
    unsigned RefCount;
};

class EngineCharacterCache
{
public:
    EngineCharacterCache();
    ~EngineCharacterCache();

    EngineCharacterBody* FindOrCreate(const Costume& key);

    // The list stays usable.
    void DeleteAll();

private:
    EngineCharacterCache(const EngineCharacterCache&) = delete;
    EngineCharacterCache& operator=(const EngineCharacterCache&) = delete;

    std::list<EngineCharacterCacheNode> m_Nodes;
};

extern EngineCharacterCache g_EngineCharacterCache;
