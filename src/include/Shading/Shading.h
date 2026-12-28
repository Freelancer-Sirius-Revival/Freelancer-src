// The interfaces of the texture, material and material animation libraries and of the material
// batcher. See also Render/Material.h.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Decomp/BitCast.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"
#include "Render/PixelFormat.h"

#include <cstddef>
#include <cstring>

// The value of a material parameter. It owns its text, which is allocated with HeapAlloc on the
// process heap, and holds a reference to its component. Floats comes first, so {} clears the whole
// value.
struct ShadingPropertyValue
{
    unsigned long Type;
    union
    {
        float Floats[4];         // MATERIAL_PARAM_FLOAT (only Floats[0]), VECTOR3, VECTOR4
        unsigned long Integer;
        char* Text;
        IDAComponent* Component;
    };

    // The type stays.
    void ReleaseOwnedPayload()
    {
        if (Type == MATERIAL_PARAM_STRING || Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (Text != nullptr)
                HeapFree(GetProcessHeap(), 0, Text);
        }
        else if (Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = Component;
            Component = nullptr;
            if (component != nullptr)
                component->Release();
        }
        Text = nullptr;
    }

    // Releases the old value when the type changes.
    void SetType(unsigned long newType)
    {
        if (newType == Type)
            return;
        ReleaseOwnedPayload();
        Type = newType;
    }

    // newType is MATERIAL_PARAM_INTEGER, WRAP_MODE, ADDRESS_MODE or UNKNOWN_10.
    void AssignInteger(unsigned long newType, unsigned long value)
    {
        SetType(newType);
        Integer = value;
    }

    // newType is MATERIAL_PARAM_FLOAT, VECTOR3 or VECTOR4.
    void AssignFloats(unsigned long newType, const float* values)
    {
        SetType(newType);
        switch (newType)
        {
        case MATERIAL_PARAM_VECTOR4:
            BitCopy(Floats[3], values[3]);
            [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            BitCopy(Floats[2], values[2]);
            BitCopy(Floats[1], values[1]);
            [[fallthrough]];
        case MATERIAL_PARAM_FLOAT:
            BitCopy(Floats[0], values[0]);
            break;
        default:
            break;
        }
    }

    // newType is MATERIAL_PARAM_STRING or TEXTURE_NAME. text can be null.
    void AssignText(unsigned long newType, const char* text)
    {
        SetType(newType);
        if (Text != nullptr)
            HeapFree(GetProcessHeap(), 0, Text);
        Text = nullptr;
        if (text == nullptr)
            return;

        const size_t size = std::strlen(text) + 1;
        char* copy = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, size));
        Text = copy;
        std::memcpy(copy, text, size);
    }

    void AssignComponent(IDAComponent* component)
    {
        SetType(MATERIAL_PARAM_COMPONENT);
        IDAComponent* previous = Component;
        Component = component;
        if (component != nullptr)
            component->AddRef();
        if (previous != nullptr)
            previous->Release();
    }

    // Copies the parameter that target points to. Type selects how it is read.
    void ReadFrom(const MaterialParamTarget& target)
    {
        switch (Type)
        {
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            target.LoadFloats(Floats, MaterialParamFloatCount(Type));
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            if (unsigned long const* integer = target.Integer())
                Integer = *integer;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            if (char** text = target.Text())
                AssignText(Type, *text);
            break;
        case MATERIAL_PARAM_COMPONENT:
            if (IDAComponent** component = target.Component())
                AssignComponent(*component);
            break;
        default:
            break;
        }
    }

    void CopyFrom(const ShadingPropertyValue* source)
    {
        const unsigned long sourceType = source->Type;
        SetType(sourceType);
        switch (sourceType)
        {
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            AssignFloats(sourceType, source->Floats);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            AssignText(sourceType, source->Text);
            break;
        case MATERIAL_PARAM_COMPONENT:
            AssignComponent(source->Component);
            break;
        default:
            Integer = source->Integer;
            break;
        }
    }
};

// One row of a material's parameter table. Current is the default value.
struct ShadingPropertyRecord
{
    unsigned long Flags;
    const char* Name;                      // in the material file ("Dc", "Dt_name")
    const char* Description;
    const char* Metadata;                  // "flcopt" (ColorizeMaterial) or empty
    ShadingPropertyValue Current;
    ShadingPropertyValue Minimum;
    ShadingPropertyValue Maximum;
};

static const char IID_IMA_DATA[] = "IMAData";
static const char IID_IMA_INSTANCE[] = "IMAInstance";

constexpr int NO_PLAYBACK_GROUP = -1;

// What an animated texture does at the end.
enum TexturePlaybackWrap
{
    TEXTURE_WRAP_CLAMP = 0,
    TEXTURE_WRAP_LOOP = 1,
    TEXTURE_WRAP_PING_PONG = 2,
};

struct RpTextureHandle;

// A frame of a texture: the texture, or null, and the part of it to draw.
struct TextureFrame
{
    RpTextureHandle* Handle;
    float U0;
    float V0;
    float U1;
    float V1;
};

// Values for the frame index of ITextureLibrary2.
enum TextureFrameSelector
{
    TEXTURE_FRAME_CURRENT = -1, // only for GetFrame
    TEXTURE_FRAME_LAST = -2,
};

// Settings of the texture library. The numbers 1, 5 and 6 have no meaning.
enum TextureLibrarySlot
{
    TEXTURE_SLOT_LOD_LOAD = 0,        // TEXTURE_LOD_LOAD: not 0 applies the size limit
    TEXTURE_SLOT_SQUARE = 2,          // 1: square when the device needs it, 2: always square
    TEXTURE_SLOT_POWER_OF_TWO = 3,    // 1 or 2: the size is a power of two
    TEXTURE_SLOT_LOD_SIZE_LIMIT = 4,  // TEXTURE_LOD_LOAD_MIN: largest mip level, 0: no limit
};

// Loads textures and plays animated ones. A record is a texture with a name; it is found by the
// CRC of the name. A playback id is one use of a texture with its own time. A group is the list of
// playback ids that LoadTextureGroup made for one file; the group 0 is the whole library.
struct ITextureLibrary2 : IDAComponent
{
    // index is a TextureLibrarySlot.
    virtual Genresult DACOM_API SetGenericSlot(int index, unsigned long value) = 0;
    virtual Genresult DACOM_API GetGenericSlot(int index, unsigned long* out) = 0;
    // Loads all textures of the node "Texture library". outGroupID can be null.
    virtual Genresult DACOM_API LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID) = 0;
    // Loads one texture of the node "Texture library".
    virtual Genresult DACOM_API LoadTextureLibrary(IFileSystem* fileSystem, const char* name) = 0;
    // Releases the playbacks of the group and then deletes all textures that nothing uses. The
    // group 0 only does the second step.
    virtual Genresult DACOM_API GarbageCollect(int groupID) = 0;
    // Advances all animated textures. Only for unused = 0.
    virtual Genresult DACOM_API TickAllPlayback(int unused, float deltaSeconds) = 0;
    virtual Genresult DACOM_API SetGroupName(int id, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int id, char* buf, unsigned long size) = 0;
    // Fails when a texture with this name exists. The caller releases the record.
    virtual Genresult DACOM_API FindOrCreateByName(const char* name, void** outTex) = 0;
    // Uses only the CRC. The caller releases the record. outTex can be null.
    virtual Genresult DACOM_API FindTextureByCRC(const NameKey* query, void** outTex) = 0;
    // Makes a playback id, which holds a reference to the record.
    virtual Genresult DACOM_API CreatePlaybackGroup(void* sourceRecord, int* outID) = 0;
    virtual Genresult DACOM_API ReleaseTextureRecord(void* record) = 0;
    virtual Genresult DACOM_API AddRefByID(int id) = 0;
    virtual Genresult DACOM_API DecRefByID(int id) = 0;
    virtual Genresult DACOM_API CopyName(void* node, char* buf, unsigned long size) = 0;
    // Fails when no texture with the new name exists; the record takes its place.
    virtual Genresult DACOM_API SetRecordName(void* record, const char* name) = 0;
    // Puts the texture with this handle at the place index of the record. An unknown handle only
    // makes a new texture and leaves the record unchanged.
    virtual Genresult DACOM_API SetSubTexture(void* record, int index, RpTextureHandle* handle) = 0;
    // childIndex is a place set by SetSubTexture.
    virtual Genresult DACOM_API SetFrameHandle(void* record, int index, unsigned long childIndex) = 0;
    virtual Genresult DACOM_API SetFrameRect(void* record, int index, float u0, float v0, float u1,
                                             float v1) = 0;
    // On an error *out is the empty frame {nullptr, 0, 0, 1, 1}.
    virtual Genresult DACOM_API GetTextureFrame(void* tex, int frame, TextureFrame* out) = 0;
    // The format of the record's first texture.
    virtual Genresult DACOM_API GetGroupPixelFormat(void* record, void* unused, int* outFormat) = 0;
    // The rate is in frames per second.
    virtual Genresult DACOM_API SetTileRate(void* record, float value) = 0;
    virtual Genresult DACOM_API GetTileRate(void* record, float* out) = 0;
    virtual Genresult DACOM_API GetFrameCount(void* record, int* out) = 0;
    // Gives the record of a playback id with a reference.
    virtual Genresult DACOM_API ResolveTextureRecord(int id, void** out) = 0;
    // Succeeds for each valid id, also when the texture has no frames.
    virtual Genresult DACOM_API GetFrame(int id, int frame, TextureFrame* out) = 0;
    virtual Genresult DACOM_API SetElapsedTime(int id, float seconds) = 0;
    virtual Genresult DACOM_API GetElapsedTime(int id, float* out) = 0;
    virtual Genresult DACOM_API SetFrameIndex(int id, unsigned int index) = 0;
    virtual Genresult DACOM_API GetFrameIndex(int id, unsigned int* out) = 0;
    virtual Genresult DACOM_API SetLocalRate(int id, float value) = 0;
    // The rate set by SetLocalRate, otherwise that of the texture.
    virtual Genresult DACOM_API GetEffectiveRate(int id, float* out) = 0;
    virtual Genresult DACOM_API SetWrapMode(int id, int mode) = 0;
    virtual Genresult DACOM_API GetWrapMode(int id, int* out) = 0;
    virtual Genresult DACOM_API AdvanceTime(int id, float deltaSeconds) = 0;
    // Returns the number of groups + 1. This is not the id of the next group.
    virtual Genresult DACOM_API PeekNextGroupID(unsigned long* out) = 0;
    // index 0 gives the group 0.
    virtual Genresult DACOM_API EnumGroup(int index, int* outID) = 0;
    virtual Genresult DACOM_API GetSubCount(int id, int* out) = 0;
    virtual Genresult DACOM_API EnumTexture(int id, int index, void** outRecord) = 0;
    virtual Genresult DACOM_API AddSubTexture(int groupID, void* record) = 0;
    virtual Genresult DACOM_API RemoveSubTexture(int groupID, void const* record) = 0;
    virtual Genresult DACOM_API PickGPUFormat(const unsigned long* src, unsigned long* outID) = 0;
    // Makes an empty group.
    virtual Genresult DACOM_API AllocateNewTextureID(int* outID) = 0;
};

// One step of a texture animation.
struct MaDelta
{
    float Duration; // seconds
    // The change for each second. The scales are stored less 1.
    float UOffsetRate;
    float VOffsetRate;
    float UScaleRate;
    float VScaleRate;
};

static_assert(sizeof(MaDelta) == 0x14, "FMaDelta 0x14");

struct MaKey
{
    float a;
    float b;
    float c;
    float d;
};

static_assert(sizeof(MaKey) == 0x10, "FMaKey 0x10");

struct MaKeyBlock
{
    unsigned long Count;
    unsigned long Flags;
    MaDelta* Deltas;
    MaKey* Keys;        // one less than Count: the first step starts from 0
};

class IImaData : public IDAComponent
{
public:
    virtual MaKeyBlock* DACOM_API KeyBlock() = 0;
    virtual void DACOM_API CRCOut(unsigned long* out) = 0;
};

class IImaInstance : public IDAComponent
{
public:
    virtual MaKeyBlock* DACOM_API GetKeyBlock() const = 0;
    virtual void DACOM_API ResetTime() = 0;
    // dt is in seconds.
    virtual void DACOM_API Tick(float dt) = 0;
    virtual bool DACOM_API FillUVMatrix(float* out) = 0;
};

// The library holds one reference to the material.
struct MaterialLibraryRecord
{
    unsigned long RefCount;
    IMaterial* Material;
};

// What the pattern of a [MaterialMap] rule is compared with. "name" in the ini file gives
// MAP_RULE_NAME.
enum MaterialMapRuleKey
{
    MAP_RULE_NAME = 0,
    MAP_RULE_TYPE = 1,
};

// Settings that apply to all materials. A value of at least 1 switches the feature on.
enum MaterialGlobalRecord
{
    MATERIAL_RECORD_DETAIL_TEXTURES = 0,   // detail textures of the detail map materials
    MATERIAL_RECORD_ATMOSPHERE = 1,
    MATERIAL_RECORD_EMISSIVE_TEXTURES = 2, // emissive texture of DcDtEt
    MATERIAL_RECORD_HUD_ANIMATION = 4,     // HUDAnimMaterial
};

struct IMaterialLibrary : IDAComponent
{
    // key is a MaterialMapRuleKey. A new rule comes before the older ones.
    virtual Genresult DACOM_API AddMapRule(int key, const char* pattern, const char* typeName) = 0;
    // Finds a rule by its pattern text. A type that does not fit into outTypeSize bytes is cut.
    virtual Genresult DACOM_API FindMapRule(int key, const char* pattern, unsigned long outTypeSize,
                                            char* outType) = 0;
    // Writes the type of the first rule that matches; a type that does not fit into outTypeSize
    // bytes is cut. Fails, without writing outType, when none does.
    virtual Genresult DACOM_API RemapType(const char* name, const char* type,
                                          unsigned long outTypeSize, char* outType) = 0;
    virtual Genresult DACOM_API RemoveMapRule(int key, const char* pattern) = 0;
    virtual Genresult DACOM_API AllocateGroup(unsigned long* outID) = 0;
    // groupIDOut is an unsigned long* or null. With it the materials of the file become a new
    // group.
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem, void* groupIDOut) = 0;
    // Materials that are in no other group are removed. The group 0 removes all that are in no
    // group.
    virtual Genresult DACOM_API DeleteGroup(int groupID) = 0;
    // The group 0 means all materials.
    virtual Genresult DACOM_API ApplyVerifyGroup(int groupID, void const* context, float extra) = 0;
    // The group 0 means all materials.
    virtual Genresult DACOM_API ResolveTexturesGroup(int groupID, float delta) = 0;
    virtual Genresult DACOM_API SetGroupName(int groupID, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int groupID, char* buffer, unsigned long size) = 0;
    // A material with this name is returned also when it has another type. The caller releases it.
    virtual Genresult DACOM_API FindOrCreate(const char* name, const char* type,
                                             IDAComponent* aggregateOuter, IMaterial** out) = 0;
    // Uses only the CRC. The caller releases the material.
    virtual Genresult DACOM_API FindMaterialByCRC(const NameKey* query, IMaterial** out) = 0;
    // groupID can be 0.
    virtual Genresult DACOM_API AddMaterial(int groupID, const NameKey* record, IMaterial* material) = 0;
    // Also removes the material from the library when it is in no other group.
    virtual Genresult DACOM_API RemoveMaterial(unsigned long groupID, const NameKey* record) = 0;
    // Includes the group 0.
    virtual Genresult DACOM_API GetGroupCount(unsigned long* outCount) = 0;
    virtual Genresult DACOM_API EnumGroup(unsigned long index, unsigned long* outID) = 0;
    // The group 0 means all materials. The caller releases the material.
    virtual Genresult DACOM_API GetGroupMaterialCount(unsigned long groupID, int* outCount) = 0;
    virtual Genresult DACOM_API EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                                   IMaterial** out) = 0;
    // index is a MaterialGlobalRecord. Also marks the record as active.
    virtual Genresult DACOM_API SetGlobalRecord(unsigned long index,
                                                 const unsigned long* value) = 0;
    virtual Genresult DACOM_API SetGlobalRecordValue(unsigned long index,
                                                      const unsigned long* value) = 0;
    virtual Genresult DACOM_API GetGlobalRecordValue(unsigned long index,
                                                      unsigned long* outValue) = 0;
    // The record is borrowed. remap applies the rules of [MaterialMap].
    virtual MaterialLibraryRecord* DACOM_API CreateAfterMap(const char* name, const char* type,
                                               bool remap, IDAComponent* aggregateOuter) = 0;
};

// Called while a bin is drawn. fieldA and fieldB are the values of SetRecordTag and
// SetRecordTagContext at the time of the Submit.
struct IMaterialBatcherEvents : IDAComponent
{
    virtual void DACOM_API BeginFlush(bool clear) = 0;
    virtual void DACOM_API EndFlush(bool clear) = 0;
    virtual void DACOM_API BeginRecord(void* material, void* fieldA, void* fieldB) = 0;
    virtual void DACOM_API EndRecord(void* material, void* fieldA, void* fieldB) = 0;
};

// What a pattern of [BatchedMaterials] is compared with ("type" and "name" in the ini file).
enum BatchRuleKind
{
    BATCH_RULE_TYPE = 1,
    BATCH_RULE_NAME = 2,
};

// The order in which the draws of a bin are sorted (Bin1SortOrder in dacom.ini).
enum BatchSortOrder
{
    BATCH_SORT_STATE = 1,               // not implemented, draws nothing
    BATCH_SORT_ASCENDING = 2,          // by the sort depth
    BATCH_SORT_DESCENDING = 3,
    BATCH_SORT_ASCENDING_TRIANGLES = 4,  // also sorts the triangles of each draw
    BATCH_SORT_DESCENDING_TRIANGLES = 5, // also sorts the triangles of each draw
    // Not implemented; both draw nothing.
    BATCH_SORT_PRIM_BACK_TO_FRONT = 6,
    BATCH_SORT_PRIM_FRONT_TO_BACK = 7,
};

// Collects draws in two bins and draws them sorted.
struct IMaterialBatcher2 : IDAComponent
{
    virtual Genresult DACOM_API ClearRules() = 0;
    virtual Genresult DACOM_API AddRule(BatchRuleKind kind, const char* pattern) = 0;
    // Removes only the first rule with this pattern.
    virtual Genresult DACOM_API RemoveRule(BatchRuleKind kind, const char* pattern) = 0;
    // The bin for the next Submit.
    virtual Genresult DACOM_API SelectBin(unsigned long index) = 0;
    // value is a BatchSortOrder.
    virtual Genresult DACOM_API SetBinSortKind(unsigned long index, void const* value) = 0;
    // The bins are drawn in the order of their keys. With a negative key each Submit draws at once.
    virtual Genresult DACOM_API SetBinOrder(unsigned long index, long key) = 0;
    virtual Genresult DACOM_API FlushBin(unsigned long index, bool clear) = 0;
    virtual Genresult DACOM_API FlushAll(bool clear) = 0;
    // The materials must exist until the flush, and with MATERIAL_SUBMIT_KEEP_VERTICES or
    // KEEP_INDICES also the vertices or indices.
    virtual Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context,
                                       unsigned long primType, unsigned long start,
                                       unsigned long count, unsigned long ibStart,
                                       unsigned long indexSpan, float sortDepth,
                                       unsigned long flags) = 0;
    // Discards the collected draws.
    virtual Genresult DACOM_API ClearBins() = 0;
    // Holds a reference.
    virtual Genresult DACOM_API SetEvents(IMaterialBatcherEvents* events) = 0;
    // The caller releases the object.
    virtual Genresult DACOM_API GetEvents(IMaterialBatcherEvents** out) const = 0;
    // Not reference counted.
    virtual Genresult DACOM_API SetRecordTag(void* value) = 0;
    virtual Genresult DACOM_API GetRecordTag(void** out) const = 0;
    // Not reference counted.
    virtual Genresult DACOM_API SetRecordTagContext(void* value) = 0;
    virtual Genresult DACOM_API GetRecordTagContext(void** out) const = 0;
};

struct IMatAnimLibrary : IDAComponent
{
    // Returns the handle of a group, or null when the file has no MaterialAnim node.
    virtual void* DACOM_API LoadAnimationGroup(IFileSystem* fileSystem) = 0;
    // groupHandle can be null or -1.
    virtual Genresult DACOM_API UnloadAnimationGroup(void* groupHandle) = 0;
    // Uses only the CRC. The caller releases the instance.
    virtual Genresult DACOM_API CreateAnimationInstance(int unused, const NameKey* query,
                                                        IImaInstance** outInstance) = 0;
    // Only for filter -1; dt is in seconds.
    virtual Genresult DACOM_API TickAnimationInstances(int filter, float dt) = 0;
};
