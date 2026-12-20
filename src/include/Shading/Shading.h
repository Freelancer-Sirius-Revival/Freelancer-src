// The public ABI of the shading libraries (Shading.dll): texture queries, shading property values,
// ITextureLibrary2, IMaterialLibrary, the material batcher and IMatAnimLibrary.
//
// ShadingPropertyValue is a tagged DWORD payload with explicit string and component ownership;
// scalar payloads keep their bit patterns and their lifetime is managed explicitly.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"
#include "Render/PixelFormat.h"

#include <cstddef>
#include <cstring>

// Tagged DWORD payload with explicit string/component ownership.
// Scalar payloads retain their bit patterns; lifetime is managed explicitly.
struct ShadingPropertyValue
{
    unsigned long Type;
    unsigned long Payload0;
    unsigned long Payload1;
    unsigned long Payload2;
    unsigned long Payload3;

    // A changed tag releases the old owned payload. The same tag preserves it.
    void SetType(unsigned long newType)
    {
        if (newType == Type)
        {
            Type = newType;
            return;
        }
        if (Type == MATERIAL_PARAM_STRING || Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)Payload0);
        }
        else if (Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = (IDAComponent*)Payload0;
            Payload0 = 0; // Clear before and after the foreign Release callback.
            if (component != nullptr)
                component->Release();
        }
        Payload0 = 0;
        Type = newType;
    }

    // Free a process-heap string or release a component without changing the tag.
    void ReleaseOwnedPayload()
    {
        if (Type == MATERIAL_PARAM_STRING || Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)Payload0);
        }
        else if (Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = (IDAComponent*)Payload0;
            Payload0 = 0; // Clear before and after the foreign Release callback.
            if (component != nullptr)
                component->Release();
        }
        Payload0 = 0;
    }

    // Integer values travel in source itself. Floats and vectors are copied from its address.
    // Duplicate strings and retain components.
    void Assign(unsigned long newType, const void* source)
    {
        SetType(newType);

        switch (newType)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            Payload0 = (unsigned long)source;
            break;
        case MATERIAL_PARAM_FLOAT:
            Payload0 = *static_cast<const unsigned long*>(source);
            break;
        case MATERIAL_PARAM_VECTOR3:
        {
            const unsigned long* words = static_cast<const unsigned long*>(source);
            Payload2 = words[2];
            Payload1 = words[1];
            Payload0 = words[0];
            break;
        }
        case MATERIAL_PARAM_VECTOR4:
        {
            const unsigned long* words = static_cast<const unsigned long*>(source);
            Payload3 = words[3];
            Payload2 = words[2];
            Payload1 = words[1];
            Payload0 = words[0];
            break;
        }
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            // Replace an old string even when the type stays the same.
            if (Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)Payload0);
            Payload0 = 0;
            const char* text = static_cast<const char*>(source);
            if (text == nullptr)
                break;

            const size_t size = std::strlen(text) + 1;
            char* copy = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, size));
            Payload0 = (unsigned long)copy;
            // Publish before copying; the copy is mandatory.
            std::memcpy(copy, text, size);
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent* previous = (IDAComponent*)Payload0;
            // Source is a const view; component reference management needs its mutable face.
            IDAComponent* component = static_cast<IDAComponent*>(const_cast<void*>(source));
            Payload0 = (unsigned long)component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
            break;
        }
        default:
            break;
        }
    }

    // The assignment: the tag of source, then its payload; strings are copied, components
    // AddRef'd. Defined in Shading's Material.cpp.
    void CopyFrom(const ShadingPropertyValue* source);
};

struct ShadingPropertyRecord
{
    unsigned long Flags;
    const char* Name;
    const char* Description;
    void* Callback;
    ShadingPropertyValue Current;
    ShadingPropertyValue Minimum;          // lower bound of the range check
    ShadingPropertyValue Maximum;          // upper bound of the range check

    // The constructor, run on each schema record at its first use: clears the metadata, the
    // three tags and the first payload words; returns this. Defined in Shading's Material.cpp.
    ShadingPropertyRecord* Construct();
};

static_assert(sizeof(ShadingPropertyValue) == 0x14, "retail typed property value stride");
static_assert(offsetof(ShadingPropertyRecord, Current) == 0x10, "property current +0x10");
static_assert(offsetof(ShadingPropertyRecord, Minimum) == 0x24, "property minimum +0x24");
static_assert(offsetof(ShadingPropertyRecord, Maximum) == 0x38, "property maximum +0x38");
static_assert(sizeof(ShadingPropertyRecord) == 0x4C, "retail property record stride");

static const char IID_IMA_DATA[] = "IMAData";
static const char IID_IMA_INSTANCE[] = "IMAInstance";

// TextureFormatIndex is declared in Render/PixelFormat.h.

// Wrap mode of a texture playback (ITextureLibrary2::SetWrapMode / GetWrapMode): what happens
// when the elapsed time leaves [0, duration].
enum TexturePlaybackWrap
{
    TEXTURE_WRAP_CLAMP = 0,    // elapsed time stops at the ends
    TEXTURE_WRAP_LOOP = 1,     // elapsed time wraps around (fmod by the duration)
    TEXTURE_WRAP_PING_PONG = 2, // the playback direction reverses at the ends
};

// One frame of a texture record as GetFrame and GetTextureFrame write it: the GPU handle of
// the frame's texture (0 when none) and its UV rectangle.
struct TextureFrame
{
    unsigned long Handle;
    float U0;
    float V0;
    float U1;
    float V1;
};

// The word form of a TextureFrame, kept for callers not yet converted.
enum TextureFrameWord
{
    TEXTURE_FRAME_HANDLE = 0,
    TEXTURE_FRAME_U0 = 1,
    TEXTURE_FRAME_V0 = 2,
    TEXTURE_FRAME_U1 = 3,
    TEXTURE_FRAME_V1 = 4,
    TEXTURE_FRAME_WORDS = 5
};

// Frame argument of ITextureLibrary2::GetFrame / GetTextureFrame / SetFrameHandle / SetFrameRect
// when it is not a frame index.
enum TextureFrameSelector
{
    TEXTURE_FRAME_CURRENT = -1, // the playback's current frame (GetFrame)
    TEXTURE_FRAME_LAST = -2,    // the last frame of the record
};

// The slots of ITextureLibrary2::SetGenericSlot / GetGenericSlot that the library reads;
// slots 1, 5 and 6 have no reader.
enum TextureLibrarySlot
{
    TEXTURE_SLOT_LOD_LOAD = 0,        // TEXTURE_LOD_LOAD: nonzero skips the mip levels above the size limit
    TEXTURE_SLOT_SQUARE = 2,          // 1 square when the device needs it, 2 always
    TEXTURE_SLOT_POWER_OF_TWO = 3,    // 1 or 2 rounds the size up to powers of two
    TEXTURE_SLOT_LOD_SIZE_LIMIT = 4,  // TEXTURE_LOD_LOAD_MIN: the largest width and height loaded; 0 none
};

// Texture groups, records, frames and playback state share one library object.
struct ITextureLibrary2 : IDAComponent
{
    // Seven generic words, indexed by TextureLibrarySlot.
    virtual Genresult DACOM_API SetGenericSlot(int index, unsigned long value) = 0;
    virtual Genresult DACOM_API GetGenericSlot(int index, unsigned long* out) = 0;
    // Load every child below "Texture library" and return the id of the resulting texture
    // group.
    virtual Genresult DACOM_API LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID) = 0;
    // Load one named child below "Texture library".
    virtual Genresult DACOM_API LoadTextureLibrary(IFileSystem* fileSystem, const char* name) = 0;
    // Release the named group's playbacks, then sweep unreferenced records across the library.
    // Group zero only runs the sweep.
    virtual Genresult DACOM_API GarbageCollect(int groupID) = 0;
    // Advance every playing entry's frame clock.
    virtual Genresult DACOM_API TickAllPlayback(int unused, float deltaSeconds) = 0;
    // Rename / read a texture group by id.
    virtual Genresult DACOM_API SetGroupName(int id, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int id, char* buf, unsigned long size) = 0;
    // Find or create a texture record by name; *outTex receives the record as from
    // FindTextureByCRC.
    virtual Genresult DACOM_API FindOrCreateByName(const char* name, void** outTex) = 0;
    // Looks up query->CRC; *outTex receives the texture record.
    virtual Genresult DACOM_API FindTextureByCRC(const NameKey* query, void** outTex) = 0;
    // AddRef sourceRecord and hand back a playback id for the id-keyed calls below.
    virtual Genresult DACOM_API CreatePlaybackGroup(void* sourceRecord, int* outID) = 0;
    // Release a texture record pointer, with cleanup. record is the pointer from
    // FindTextureByCRC, not an integer id.
    virtual Genresult DACOM_API ReleaseTextureRecord(void* record) = 0;
    // AddRef / release a playback entry by id.
    virtual Genresult DACOM_API AddRefByID(int id) = 0;
    virtual Genresult DACOM_API DecRefByID(int id) = 0;
    // Bounded copy of a resolved entry's name.
    virtual Genresult DACOM_API CopyName(void* node, char* buf, unsigned long size) = 0;
    // Replace a record's name and re-index it in the by-name map. The name lookup here is a
    // linear scan over merged entries.
    virtual Genresult DACOM_API SetRecordName(void* record, const char* name) = 0;
    // Place a texture id into a record's child slot, creating an anonymous texture record
    // when the id is not registered.
    virtual Genresult DACOM_API SetSubTexture(void* record, int index, int textureID) = 0;
    // Write one frame's handle / UV rect.
    virtual Genresult DACOM_API SetFrameHandle(void* record, int index, unsigned long handle) = 0;
    virtual Genresult DACOM_API SetFrameRect(void* record, int index, float u0, float v0, float u1,
                                             float v1) = 0;
    // tex is a record from FindTextureByCRC. TEXTURE_FRAME_LAST selects the last frame. On a
    // miss or a null record out is {0, 0.0, 0.0, 1.0, 1.0} and the result is -1.
    virtual Genresult DACOM_API GetTextureFrame(void* tex, int frame, TextureFrame* out) = 0;
    // The GPU pixel format of a multi-frame record's first child; param2 is not read.
    virtual Genresult DACOM_API GetGroupPixelFormat(void* record, void* param2, int* outFormat) = 0;
    // TileRate and frame count of a record.
    virtual Genresult DACOM_API SetTileRate(void* record, float value) = 0;
    virtual Genresult DACOM_API GetTileRate(void* record, float* out) = 0;
    virtual Genresult DACOM_API GetFrameCount(void* record, int* out) = 0;
    // Retain the playback source before checking library membership. A missing source in
    // the library leaves that reference held and out untouched.
    virtual Genresult DACOM_API ResolveTextureRecord(int id, void** out) = 0;
    // A valid playback ID returns success even if the requested frame yields an empty result.
    virtual Genresult DACOM_API GetFrame(int id, int frame, TextureFrame* out) = 0;
    // Playback-state accessors, keyed by playback id.
    virtual Genresult DACOM_API SetElapsedTime(int id, float seconds) = 0;
    virtual Genresult DACOM_API GetElapsedTime(int id, float* out) = 0;
    virtual Genresult DACOM_API SetFrameIndex(int id, unsigned int index) = 0;
    virtual Genresult DACOM_API GetFrameIndex(int id, unsigned int* out) = 0;
    virtual Genresult DACOM_API SetLocalRate(int id, float value) = 0;
    // Use the local rate when enabled, otherwise the source's tile rate.
    virtual Genresult DACOM_API GetEffectiveRate(int id, float* out) = 0;
    virtual Genresult DACOM_API SetWrapMode(int id, int mode) = 0;
    virtual Genresult DACOM_API GetWrapMode(int id, int* out) = 0;
    virtual Genresult DACOM_API AdvanceTime(int id, float deltaSeconds) = 0;
    // Peek the next group id.
    virtual Genresult DACOM_API PeekNextGroupID(unsigned long* out) = 0;
    // Ordinal 0 maps to the reserved id 0; later ordinals enumerate the named groups and
    // return their stored ids.
    virtual Genresult DACOM_API EnumGroup(int index, int* outID) = 0;
    // The canonical record count for id 0, else the playback member count of a named group.
    virtual Genresult DACOM_API GetSubCount(int id, int* out) = 0;
    // Group zero enumerates records in CRC order. Other groups resolve playback IDs.
    virtual Genresult DACOM_API EnumTexture(int id, int index, void** outRecord) = 0;
    virtual Genresult DACOM_API AddSubTexture(int groupID, void* record) = 0;
    virtual Genresult DACOM_API RemoveSubTexture(int groupID, void* record) = 0;
    // Keep DXT formats and use the first matching map row for other formats.
    virtual Genresult DACOM_API PickGPUFormat(const unsigned long* src, unsigned long* outID) = 0;
    // Allocate a fresh unnamed group with no playback members.
    virtual Genresult DACOM_API AllocateNewTextureID(int* outID) = 0;

    // The word form of GetTextureFrame and GetFrame (TextureFrameWord), kept for callers not
    // yet converted.
    Genresult GetTextureFrame(void* tex, int frame, unsigned long* out)
    {
        return GetTextureFrame(tex, frame, reinterpret_cast<TextureFrame*>(out));
    }
    Genresult GetFrame(int id, int frame, unsigned long* out)
    {
        return GetFrame(id, frame, reinterpret_cast<TextureFrame*>(out));
    }
};

// Material animation key data shared by the library and its instances.
struct MaDelta
{
    float Duration; // +0 read by Tick
    // Per-second change of the matching MaKey value (FillUVMatrix): A and B are
    // offsets, C and D are scales less one.
    float UOffsetRate; // +4
    float VOffsetRate; // +8
    float UScaleRate; // +C
    float VScaleRate; // +10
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
    unsigned long Count; // MACount
    unsigned long Flags; // MAFlags
    MaDelta* Deltas;    // MADeltas
    MaKey* Keys;        // MAKeys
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
    virtual MaKeyBlock* DACOM_API GetKeyBlock() = 0;
    virtual void DACOM_API ResetTime() = 0;
    // Advance in seconds. An exact endpoint stays in the current frame.
    virtual void DACOM_API Tick(float dt) = 0;
    // Write a 4x4 UV transform from the current key and its rates of change.
    virtual unsigned char DACOM_API FillUVMatrix(float* out) = 0;
};

// Borrowed library master payload; ownership changes through library operations.
struct MaterialLibraryRecord
{
    unsigned long RefCount;
    IMaterial* Material;
};

// Key of a material map rule (IMaterialLibrary::AddMapRule; the "name" selector of the
// [MaterialMap] ini lines gives 0, everything else 1).
enum MaterialMapRuleKey
{
    MAP_RULE_NAME = 0, // the pattern matches the material name
    MAP_RULE_TYPE = 1, // the pattern matches the material type
};

// The global material records the materials read (IMaterialLibrary::SetGlobalRecord,
// SetGlobalRecordValue, GetGlobalRecordValue). A value of at least 1 turns the feature on.
enum MaterialGlobalRecord
{
    MATERIAL_RECORD_DETAIL_TEXTURES = 0,   // the detail map materials draw their detail texture
    MATERIAL_RECORD_ATMOSPHERE = 1,        // the atmosphere material draws
    MATERIAL_RECORD_EMISSIVE_TEXTURES = 2, // DcDtEt draws its emissive texture
    MATERIAL_RECORD_HUD_ANIMATION = 4,     // HUDAnimMaterial plays its material animation
};

struct IMaterialLibrary : IDAComponent
{
    // Prepend a compiled mapping rule; MAP_RULE_NAME matches the material name, MAP_RULE_TYPE
    // the material type. Deformable2 uses MAP_RULE_NAME.
    virtual Genresult DACOM_API AddMapRule(int key, const char* pattern, const char* typeName) = 0;
    // Exact key/pattern lookup; param3 is not read.
    virtual Genresult DACOM_API FindMapRule(int key, const char* pattern, void* param3,
                                            char* outType) = 0;
    // Match name/type rules and copy the mapped type; param3 is ignored.
    virtual Genresult DACOM_API RemapType(const char* name, const char* type,
                                          void* param3, char* outType) = 0;
    // Remove the first exact key/pattern rule.
    virtual Genresult DACOM_API RemoveMapRule(int key, const char* pattern) = 0;
    virtual Genresult DACOM_API AllocateGroup(unsigned long* outID) = 0;
    // Supply a group ID output to retain the loaded materials as a group.
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem, void* groupIDOut) = 0;
    // Not implemented: returns 0xFFFFFFF9 and ignores both arguments.
    virtual Genresult DACOM_API UnsupportedOperation(void* param1, void* param2) = 0;
    // Delete one group, or clear the library for id 0.
    virtual Genresult DACOM_API DeleteGroup(int groupID) = 0;
    // Verify one group, or all materials when groupID is zero.
    virtual Genresult DACOM_API ApplyVerifyGroup(int groupID, void* context, float extra) = 0;
    // Resolve one group, or all materials when groupID is zero.
    virtual Genresult DACOM_API ResolveTexturesGroup(int groupID, float delta) = 0;
    // Set / get the name stored on a group.
    virtual Genresult DACOM_API SetGroupName(int groupID, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int groupID, char* buffer, unsigned long size) = 0;
    // An existing name CRC wins regardless of type. The caller receives a reference.
    virtual Genresult DACOM_API FindOrCreate(const char* name, const char* type,
                                             IDAComponent* aggregateOuter, IMaterial** out) = 0;
    // Look up query->CRC and AddRef; no create. A miss returns -1.
    virtual Genresult DACOM_API FindMaterialByCRC(const NameKey* query, IMaterial** out) = 0;
    // Add to the material map and, for a nonzero groupID, to the group.
    virtual Genresult DACOM_API AddMaterial(int groupID, const NameKey* record, IMaterial* material) = 0;
    // Group zero drops the library reference. Other groups lose the first matching entry.
    virtual Genresult DACOM_API RemoveMaterial(unsigned long groupID, const NameKey* record) = 0;
    // The group count plus the reserved group zero.
    virtual Genresult DACOM_API GetGroupCount(unsigned long* outCount) = 0;
    // Enumerate group IDs, including the reserved group zero.
    virtual Genresult DACOM_API EnumGroup(unsigned long index, unsigned long* outID) = 0;
    // Group member count / enumeration; group zero addresses the complete material map.
    virtual Genresult DACOM_API GetGroupMaterialCount(unsigned long groupID, int* outCount) = 0;
    virtual Genresult DACOM_API EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                                   IMaterial** out) = 0;
    // Grow the process-wide 8-byte record array through index, mark the selected record
    // active, and copy value[0] into its Value.
    virtual Genresult DACOM_API SetGlobalRecord(unsigned long index,
                                                 const unsigned long* value) = 0;
    // Overwrite / read a record's Value.
    virtual Genresult DACOM_API SetGlobalRecordValue(unsigned long index,
                                                      const unsigned long* value) = 0;
    virtual Genresult DACOM_API GetGlobalRecordValue(unsigned long index,
                                                      unsigned long* outValue) = 0;
    // Returns a borrowed master record; remap enables the [MaterialMap] remapping.
    virtual MaterialLibraryRecord* DACOM_API CreateAfterMap(const char* name, const char* type,
                                               unsigned char remap, IDAComponent* aggregateOuter) = 0;
};

// Flush callbacks; fieldA and fieldB are the borrowed tags stored with the queued record.
struct IMaterialBatcherEvents : IDAComponent
{
    virtual void DACOM_API BeginFlush(unsigned char clear) = 0;
    virtual void DACOM_API EndFlush(unsigned char clear) = 0;
    virtual void DACOM_API BeginRecord(void* material, void* fieldA, void* fieldB) = 0;
    virtual void DACOM_API EndRecord(void* material, void* fieldA, void* fieldB) = 0;
};

// Kind of a batching rule (IMaterialBatcher2::AddRule; the "type" and "name" keys of the
// [BatchedMaterials] ini section).
enum BatchRuleKind
{
    BATCH_RULE_TYPE = 1, // the pattern matches the material type
    BATCH_RULE_NAME = 2, // the pattern matches the material name
};

// Sort order of a batcher bin (IMaterialBatcher2::SetBinSortKind, ini key Bin1SortOrder).
enum BatchSortOrder
{
    BATCH_SORT_STATE = 1,               // not implemented: FlushOne only warns and draws nothing
    BATCH_SORT_ASCENDING = 2,          // records by ascending sort key
    BATCH_SORT_DESCENDING = 3,          // records by descending sort key
    BATCH_SORT_ASCENDING_TRIANGLES = 4,  // as BATCH_SORT_ASCENDING, then the triangles of every record by ascending depth
    BATCH_SORT_DESCENDING_TRIANGLES = 5, // as BATCH_SORT_DESCENDING, then the triangles of every record by descending depth
    // The per-primitive orders, named in the order of FlushOne's warning text (which value is
    // which is not known). Not implemented: FlushOne only warns and draws nothing.
    BATCH_SORT_PRIM_BACK_TO_FRONT = 6,
    BATCH_SORT_PRIM_FRONT_TO_BACK = 7,
};

// Queues geometry in two ordered bins and drives flush callbacks.
struct IMaterialBatcher2 : IDAComponent
{
    // Clear the compiled name/type rules.
    virtual Genresult DACOM_API ClearRules() = 0;
    // Append a kind/pattern rule.
    virtual Genresult DACOM_API AddRule(unsigned long kind, const char* pattern) = 0;
    // Remove the first exact kind/pattern rule.
    virtual Genresult DACOM_API RemoveRule(unsigned long kind, const char* pattern) = 0;
    // Select one of the two queue bins.
    virtual Genresult DACOM_API SelectBin(unsigned long index) = 0;
    // Set the sort order of a bin (BatchSortOrder).
    virtual Genresult DACOM_API SetBinSortKind(unsigned long index, void* value) = 0;
    // Set the signed bin ordering key; a negative key disables batching.
    virtual Genresult DACOM_API SetBinOrder(unsigned long index, long key) = 0;
    // Flush one indexed bin.
    virtual Genresult DACOM_API FlushBin(unsigned long index, unsigned char clear) = 0;
    // Flush the bins in the configured order.
    virtual Genresult DACOM_API FlushAll(unsigned char clear) = 0;
    // A queued draw borrows both materials until flush. KEEP_VERTICES and KEEP_INDICES
    // also require the corresponding buffers to remain valid until then.
    virtual Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context,
                                       unsigned long primType, unsigned long start,
                                       unsigned long count, unsigned long ibStart,
                                       unsigned long indexSpan, float sortDepth,
                                       unsigned long flags) = 0;
    // Clear both bin queues and synchronize the frame value.
    virtual Genresult DACOM_API ClearBins() = 0;
    // Returns success; ignores the argument.
    virtual Genresult DACOM_API NoOp(void* param1) = 0;
    // Store and AddRef the events sink, Release the previous one.
    virtual Genresult DACOM_API SetEvents(IMaterialBatcherEvents* events) = 0;
    // Return the events sink with a reference.
    virtual Genresult DACOM_API GetEvents(IMaterialBatcherEvents** out) = 0;
    // Set the borrowed record tag (BeginRecord/EndRecord fieldA).
    virtual Genresult DACOM_API SetRecordTag(void* value) = 0;
    // Get the borrowed record tag.
    virtual Genresult DACOM_API GetRecordTag(void** out) = 0;
    // Set the borrowed tag context (BeginRecord/EndRecord fieldB).
    virtual Genresult DACOM_API SetRecordTagContext(void* value) = 0;
    // Get the borrowed tag context.
    virtual Genresult DACOM_API GetRecordTagContext(void** out) = 0;
};

struct IMatAnimLibrary : IDAComponent
{
    // Load the MaterialAnim directories into an opaque group.
    virtual void* DACOM_API LoadAnimationGroup(IFileSystem* fileSystem) = 0;
    // A null or -1 group does nothing; otherwise erase the group's data CRCs from the
    // library map first, then release all group references and the group.
    virtual Genresult DACOM_API UnloadAnimationGroup(void* groupHandle) = 0;
    // query->CRC -> IImaInstance; param1 is ignored.
    virtual Genresult DACOM_API CreateAnimationInstance(int param1, const NameKey* query,
                                                        IImaInstance** outInstance) = 0;
    // A filter of -1 ticks every linked instance.
    virtual Genresult DACOM_API TickAnimationInstances(int filter, float dt) = 0;
};
