// Loads character models from costumes and plays their animations.
//
// Retail: freelancer.exe, cmn\EngineCharacter.h.

#include "EngineCharacter.h"

#include "GameFlow/CharacterInfoDB.h"
#include "Common/Hardpoint.h"
#include "Common/INIReader.h"
#include "Common/MiscUtil.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/BitCast.h"

#include <stdint.h>
#include <string.h>

namespace
{
    char const* CStrOrEmpty(std::string const& text)
    {
        return text.c_str();
    }

    // The bones of every LOD.
    const unsigned long DEFORM_SKIN_ALL_LODS = 0xFFFFFFFF;

    // DeformPartDesc::Flags: load only the first LOD.
    const unsigned long DEFORM_PART_STOP_AFTER_LOD0 = 1;

    const int NO_FREE_SLOT = -1;

    void EmptyName(FixedString<0x80>& name)
    {
        name.Length = 0;
        name.Data[0] = '\0';
    }
} // namespace

// The body must be the first part.
// Retail: 0x004c9f00
EngineCharacterBodyDesc::EngineCharacterBodyDesc(Costume const& source)
{
    for (int index = 0; index < PART_CAPACITY; ++index)
    {
        m_Entry[index].LODCount = 0;
        m_Entry[index].LODs = nullptr;
        m_Entry[index].Field_0x08 = 0;
        m_Entry[index].Path = nullptr;
        m_Entry[index].Flags = 0;
        m_Entry[index].LODLimit = DEFORM_SKIN_ALL_LODS;
    }
    for (int index = 0; index < PART_CAPACITY; ++index)
    {
        m_Part[index].Path.Length = 0;
        m_Part[index].Path.Data[0] = '\0';
    }
    m_Table.Count = 0;
    m_Table.Entries = &m_Entry[0];

    unsigned long const bodyID = source.PartIDs[COSTUME_BODY];
    CostumeDescriptions const* descs = GetCostumeDescriptions();
    if (bodyID != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(BODYPART_BODY, bodyID);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
        int const old = m_Table.Count;
        if (old < PART_CAPACITY)
        {
            m_Table.Count = old + 1;
            int slot = old;
            if (old != 0)
            {
                ShiftPartsUp();
                slot = 0;
            }
            SetPart(slot, BODYPART_BODY, path);
        }
    }

    unsigned long const headID = source.PartIDs[COSTUME_HEAD];
    descs = GetCostumeDescriptions();
    if (headID != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(BODYPART_HEAD, headID);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
        int const old = m_Table.Count;
        if (old < PART_CAPACITY)
        {
            m_Table.Count = old + 1;
            SetPart(old, BODYPART_HEAD, path);
        }
    }

    unsigned long const leftHandID = source.PartIDs[COSTUME_LEFT_HAND];
    descs = GetCostumeDescriptions();
    if (leftHandID != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(BODYPART_LEFT_HAND, leftHandID);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
        AddPart(BODYPART_LEFT_HAND, path);
    }

    unsigned long const rightHandID = source.PartIDs[COSTUME_RIGHT_HAND];
    descs = GetCostumeDescriptions();
    if (rightHandID == 0)
        return;

    char const* path = nullptr;
    Bodypart const* const found = descs->FindBodypart(BODYPART_RIGHT_HAND, rightHandID);
    if (found != nullptr)
        path = CStrOrEmpty(found->Mesh);
    int const old = m_Table.Count;
    if (old < PART_CAPACITY)
    {
        m_Table.Count = old + 1;
        SetPart(old, BODYPART_RIGHT_HAND, path);
    }
}

// Retail: 0x004ca070
void EngineCharacterBodyDesc::AddPart(int typeID, char const* path)
{
    int slot = m_Table.Count;
    if (slot >= PART_CAPACITY)
        return;
    m_Table.Count = slot + 1;
    if (typeID == BODYPART_BODY && slot != 0)
    {
        ShiftPartsUp();
        slot = 0;
    }
    SetPart(slot, typeID, path);
}

// Retail: 0x004ca220
void EngineCharacterBodyDesc::SetPart(int index, int typeID, char const* path)
{
    EngineCharacterPartPath& record = m_Part[index];
    record.Path = path; // null becomes ""
    record.Source.FileSystem = DALib::g_DataFileSystem;
    record.Source.Name = record.Path.Data;
    DeformPartDesc& slot = m_Entry[index];
    slot.LODs = &record.Source;
    slot.Field_0x08 = 0;
    slot.Path = nullptr;
    slot.LODCount = 1;
    slot.Flags = DEFORM_PART_STOP_AFTER_LOD0;
    record.TypeID = typeID;
}

// Retail: 0x004ca2f0
void EngineCharacterBodyDesc::ShiftPartsUp()
{
    for (int index = PART_CAPACITY - 1; index >= 1; --index)
    {
        EngineCharacterPartPath& to = m_Part[index];
        EngineCharacterPartPath const& from = m_Part[index - 1];
        to.Path = from.Path.Data;
        to.TypeID = from.TypeID;
        to.Source = from.Source;
        m_Entry[index] = m_Entry[index - 1];
        m_Entry[index].LODs = &to.Source;
        to.Source.Name = to.Path.Data;
    }
}

// The material libraries stay loaded during CreateAlias.
// Retail: 0x004ca3c0
void* EngineCharacterBodyDesc::CreateDeformable()
{
    void* instance = nullptr;
    if (m_Table.Count == 0)
        return nullptr;

    Archetype::CliMaterialEntry* materials[PART_CAPACITY];
    for (int index = 0; index < m_Table.Count; ++index)
    {
        char const* const pathText = m_Table.Entries[index].LODs->Name;
        materials[index] =
            Archetype::ResolveMaterialEntry(pathText, true, DEFAULT_TEXTURE_SIZE_LIMIT);
    }

    if (DALib::g_Deform->CreateAlias(&instance, &m_Table, nullptr, nullptr, nullptr) != GR_OK)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: BodyDesc - failed to create deformable with %d parts\n",
              __FILE__, __LINE__, m_Table.Count);
        instance = nullptr;
    }

    for (int index = 0; index < m_Table.Count; ++index)
        Archetype::ReleaseMaterialEntrySlot(&materials[index]);
    return instance;
}

// Retail: 0x004c9de0
EngineCharacterAccessoryLink::EngineCharacterAccessoryLink()
{
    Mesh.Length = 0;
    Mesh.Data[0] = '\0';
    AccessoryHardpoint.Length = 0;
    AccessoryHardpoint.Data[0] = '\0';
    CharacterHardpoint.Length = 0;
    CharacterHardpoint.Data[0] = '\0';
}

// Retail: 0x004c9e20
InstanceIndex EngineCharacterAccessoryLink::Connect(long bone)
{
    const InstanceIndex instance = MiscUtilLoadEngineInstance(
        Mesh.Data, nullptr, &MaterialPaths, nullptr, nullptr);
    long hardpoint = INVALID_INSTANCE_INDEX;
    bool failed = true;
    if (FindHardpoint(bone, CharacterHardpoint.Data, hardpoint))
    {
        NameKey accessoryKey;
        accessoryKey.Name = AccessoryHardpoint.Data;
        accessoryKey.CRC = DACOM_CRC::GetCRC32(AccessoryHardpoint.Data);
        NameKey characterKey;
        characterKey.Name = CharacterHardpoint.Data;
        characterKey.CRC = DACOM_CRC::GetCRC32(CharacterHardpoint.Data);
        failed = DALib::g_Hardpoint->ConnectHardpoints(hardpoint,
                                                     &characterKey, instance,
                                                     &accessoryKey) != 0;
    }
    if (!failed)
        return instance;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Accessory - connection failed! (%s)  acc_hp='%s'  "
          "obj_hp='%s'\n",
          __FILE__, __LINE__, Mesh.Data, AccessoryHardpoint.Data,
          CharacterHardpoint.Data);
    return instance;
}

EngineCharacterBody::EngineCharacterBody()
{
    TransformSetIdentity(m_RootTransform);
    m_Deformable = nullptr;
    for (int index = 0; index < PLAYBACK_SLOT_COUNT; ++index)
    {
        EmptyName(m_AnimNames[index]);
        m_AnimIDs[index] = PLAYBACK_SLOT_FREE;
    }
    m_AnimRate = 1.0f;
}

// Retail: 0x004ca530
EngineCharacterBody::~EngineCharacterBody()
{
    Reset();
}

// Retail: 0x004c9a30
void EngineCharacterBody::StopAnimations()
{
    if (m_Deformable == nullptr)
        return;
    DALib::g_Deform->DestroyAll(m_Deformable);
    for (int index = 0; index < PLAYBACK_SLOT_COUNT; ++index)
    {
        if (m_AnimIDs[index] != PLAYBACK_SLOT_FREE)
        {
            EmptyName(m_AnimNames[index]);
            m_AnimIDs[index] = PLAYBACK_SLOT_FREE;
        }
    }
}

// Retail: 0x004ca4b0
void EngineCharacterBody::Reset()
{
    StopAnimations();
    for (int index = 0; index < ACCESSORY_HOLDER_COUNT; ++index)
        m_Accessories[index].Release();
    if (m_Deformable != nullptr)
    {
        DALib::g_Deform->Destroy(m_Deformable);
        m_Deformable = nullptr;
    }
}

// Retail: 0x004ca480
long EngineCharacterBody::GetRootBone() const
{
    int bone = INVALID_INSTANCE_INDEX;
    if (m_Deformable != nullptr)
        DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    return bone;
}

// Retail: 0x004cba10
Transform* EngineCharacterBody::GetRootTransform(Transform* out) const
{
    int bone = INVALID_INSTANCE_INDEX;
    if (m_Deformable != nullptr)
        DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    const Transform* const source = DALib::g_Engine->GetInstanceTransform(bone);
    *out = *source;
    return out;
}

// Retail: 0x004cba60
void EngineCharacterBody::Advance(float dt)
{
    if (m_Deformable == nullptr)
        return;
    float const scaled = dt * m_AnimRate;

    int bone = INVALID_INSTANCE_INDEX;
    DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    DALib::g_Anim->MixerWalk((unsigned long)bone, scaled);

    int root = INVALID_INSTANCE_INDEX;
    DALib::g_Deform->GetFirstBone(m_Deformable, &root);
    DALib::g_Engine->UpdateInstance(root, 0, scaled);

    int running = 0;
    DALib::g_Deform->GetListCount(m_Deformable, &running);
    if (running != 0)
        return;

    for (int index = 0; index < PLAYBACK_SLOT_COUNT; ++index)
    {
        EmptyName(m_AnimNames[index]);
        m_AnimIDs[index] = PLAYBACK_SLOT_FREE;
    }
}

// Retail: 0x0059b220
bool EngineCharacterBody::Build(Costume const& key)
{
    Reset();

    {
        EngineCharacterBodyDesc desc(key);
        m_Deformable = desc.CreateDeformable();
    }

    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    CMeshHolder* holder = &m_Accessories[0];
    for (int index = 0; index < (int)key.AccessoryCount; ++index, ++holder)
    {
        if (index >= EngineCharacterBody::ACCESSORY_HOLDER_COUNT)
            break;
        Accessory const* const found = descs->FindAccessory(key.AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link;
        link.Mesh = CStrOrEmpty(found->Mesh);
        link.CharacterHardpoint = CStrOrEmpty(found->CharacterHardpoint);
        link.AccessoryHardpoint = CStrOrEmpty(found->AccessoryHardpoint);
        holder->EngineInstance = link.Connect(GetRootBone());

        // Only the first material library is used.
        if (found->Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->Materials.front());
        CacheString material;
        material.Value = StringAlloc(first, true);
        holder->SetMaterials(material.Value, nullptr);
    }

    return m_Deformable != nullptr;
}

// Retail: 0x00560a80
bool EngineCharacterBody::IsPlaybackIdle() const
{
    int running = 0;
    DALib::g_Deform->GetListCount(m_Deformable, &running);
    return running == 0;
}

// Retail: 0x00560ab0
bool EngineCharacterBody::PlayAnimation(char const* name, unsigned time, float blendDuration, float speed,
                                         int flags)
{
    GetRootTransform(&m_RootTransform);

    if (name == nullptr || name[0] == '\0')
        return false;

    int slot = NO_FREE_SLOT;
    for (int index = 0; index < PLAYBACK_SLOT_COUNT; ++index)
    {
        if (m_AnimIDs[index] == PLAYBACK_SLOT_FREE)
        {
            slot = index;
            break;
        }
    }

    // All slots in use: the running animations continue.
    if (slot == NO_FREE_SLOT)
        return false;
    m_AnimNames[slot] = name;

    void* const script = GetCharacterInfoDB()->AcquireScriptByName(m_AnimNames[slot].Data);

    // The floats go through as their bits.
    Genresult const result = DALib::g_Deform->Play(m_Deformable, &m_AnimIDs[slot], script,
                                                 const_cast<char*>(name), BitCast<void*>(time),
                                                 BitCast<void*>(blendDuration), BitCast<void*>(speed),
                                                 BitCast<void*>(1.0f),
                                                 BitCast<void*>((unsigned)flags),
                                                 BitCast<void*>(-1.0f), nullptr);
    if (result != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
              __FILE__, __LINE__, name);
    }
    return result == GR_OK;
}

EngineCharacterCache g_EngineCharacterCache;

// Retail: 0x004c98c0
EngineCharacterCache::EngineCharacterCache()
{
}

// Retail: 0x004c9900
EngineCharacterCache::~EngineCharacterCache()
{
    std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin();
    while (it != m_Nodes.end())
    {
        EngineCharacterBody* const body = it->Body;
        if (body != nullptr)
        {
            delete body;
        }
        it = m_Nodes.erase(it);
    }
}

// A costume whose load failed is kept too and gives null from then on.
// Retail: 0x004c9a80
EngineCharacterBody* EngineCharacterCache::FindOrCreate(Costume const& key)
{
    for (EngineCharacterCacheNode& node : m_Nodes)
    {
        if (CostumeIsEqual(node.CostumeKey, key))
        {
            ++node.RefCount;
            return node.Body;
        }
    }

    EngineCharacterCacheNode node;
    node.CostumeKey.PartIDs[COSTUME_HEAD] = key.PartIDs[COSTUME_HEAD];
    node.CostumeKey.PartIDs[COSTUME_BODY] = key.PartIDs[COSTUME_BODY];
    node.CostumeKey.PartIDs[COSTUME_LEFT_HAND] = key.PartIDs[COSTUME_LEFT_HAND];
    node.CostumeKey.PartIDs[COSTUME_RIGHT_HAND] = key.PartIDs[COSTUME_RIGHT_HAND];
    node.CostumeKey.AccessoryCount = key.AccessoryCount;
    for (unsigned index = 0; (int)index < (int)key.AccessoryCount;
         ++index)
        node.CostumeKey.AccessoryIDs[index] = key.AccessoryIDs[index];

    EngineCharacterBody* body = new EngineCharacterBody();
    {
        EngineCharacterBodyDesc desc(key);
        body->m_Deformable = desc.CreateDeformable();
    }

    // More accessories than holders are possible with a mod's costume or in a packet; the rest is
    // left out.
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    CMeshHolder* holder = &body->m_Accessories[0];
    for (int index = 0; index < (int)key.AccessoryCount; ++index, ++holder)
    {
        if (index >= EngineCharacterBody::ACCESSORY_HOLDER_COUNT)
            break;
        Accessory const* const found = descs->FindAccessory(key.AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link;
        link.Mesh = CStrOrEmpty(found->Mesh);
        link.CharacterHardpoint = CStrOrEmpty(found->CharacterHardpoint);
        link.AccessoryHardpoint = CStrOrEmpty(found->AccessoryHardpoint);
        holder->EngineInstance = link.Connect(body->GetRootBone());

        // Only the first material library is used.
        if (found->Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->Materials.front());
        CacheString material;
        material.Value = StringAlloc(first, true);
        holder->SetMaterials(material.Value, nullptr);
    }

    if (body->m_Deformable == nullptr)
    {
        delete body;
        body = nullptr;
    }

    node.Body = body;
    node.RefCount = 1;
    m_Nodes.push_back(node);
    return body;
}

void EngineCharacterCache::DeleteAll()
{
    std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin();
    while (it != m_Nodes.end())
    {
        delete it->Body;
        it = m_Nodes.erase(it);
    }
}
