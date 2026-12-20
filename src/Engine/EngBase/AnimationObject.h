// The Animation component: animation tracks and names, CAnimScript, the bind and play
// records, the mixer nodes and stacks, the playbacks, the animation facets and
// CAnimationObject.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class AnimationObject.

#pragma once

#include "EngBaseInternal.h"

// Track copies retain the channel and duplicate names; destruction releases them.
struct AnimTrack
{
    struct CChannelArchetypeObject* Channel = nullptr;
    unsigned long ParentCRC = 0;
    unsigned long ChildCRC = 0;
    char* ParentName = nullptr;                        // malloc'd by ReadUTFNameCRC
    char* ChildName = nullptr;

    AnimTrack() = default;
    AnimTrack(const AnimTrack& other);
    ~AnimTrack();
    AnimTrack& operator=(const AnimTrack&) = delete;

    // Defined in Anim.cpp.
    void LoadChannelNode(IFileSystem* fileSystem);
};

// Script animation value owns tracks and retains its longest channel.
struct AnimNameEntry
{
    // The channel archetype with the longest duration, AddRef'd. Read by GetNamedDuration and
    // GetScriptDuration.
    struct CChannelArchetypeObject* LongestChannel = nullptr;
    // Set to 1 once a "Root height" file was read.
    unsigned long HasRootHeight = 0;
    // The "Root height" float, read back by GetNamedRootHeight and GetPlaybackRootHeight.
    float RootHeight = 0.0f;
    char* Name = nullptr;                    // _strdup'd
    std::vector<AnimTrack> Tracks;          // in file order

    AnimNameEntry() = default;
    ~AnimNameEntry();                       // Anim.cpp
    AnimNameEntry(const AnimNameEntry&) = delete;
    AnimNameEntry& operator=(const AnimNameEntry&) = delete;

    // Defined in Anim.cpp.
    void LoadScriptMaps(const char* name, IFileSystem* fileSystem);

private:
    // The steps of LoadScriptMaps (Anim.cpp).
    void ReadRootHeight(IFileSystem* fileSystem, int findHandle, const char* fileName);
    void LoadMapTrack(IFileSystem* mapFs, const char* mapName, float* bestDuration);

public:
};

// The script's name map, keyed by CRC32 of the name and compared unsigned; every walk over it
// (EnumScriptNames, GetFirstInstanceField) visits the keys in ascending order.
using AnimNameMap = std::map<unsigned long, AnimNameEntry>;

// Private reference-counted script handle; public callers use it opaquely.
class CAnimScript
{
public:
    // Answers -1.
    virtual unsigned long DACOM_API RejectOperation(void* param1, void* param2);
    virtual unsigned long DACOM_API AddRef();
    // Deletes the script at zero.
    virtual unsigned long DACOM_API Release();

    AnimNameMap Names;
    unsigned long RefCount = 1;

protected:
    // Only Release destroys a script.
    ~CAnimScript() = default;
};

// The invalid script handle as a script pointer.
CAnimScript* const INVALID_ANIM_SCRIPT = reinterpret_cast<CAnimScript*>((ptrdiff_t)-1);

#include "TypedChannel.h"  // the mixer below needs CTypedChannel

// Animation mixer: bind-key and descriptor maps hold linked evaluation nodes.

struct CMixerNode;
struct CMixerLeaf;

// The evaluation stack of MixerWalkPlayback: the nodes of one mixer list, head first.
struct MixerStack
{
private:
    std::vector<CMixerNode*> m_Nodes;

public:
    unsigned long GetCount() const { return (unsigned long)m_Nodes.size(); }

    // Defined in Mixer.cpp.
    void Push(CMixerNode* node);
    // Defined in Mixer.cpp.
    CMixerNode* Pop();
    // Defined in Mixer.cpp.
    void Evaluate(float* out);
};

// The value of the inner map: head, tail, count, and the blend duration MixerBlendAttach
// records and MixerWalkPlayback reads back.
struct MixerList
{
    CMixerNode* Head;
    CMixerNode* Tail;
    unsigned long Count;
    float BlendDuration;

    // The empty list.
    void Reset()
    {
        Head = nullptr;
        Tail = nullptr;
        Count = 0;
        BlendDuration = 0.0f;
    }

    // Mixer list primitives (Mixer.cpp).
    void Append(CMixerNode* node);
    void InsertBefore(CMixerNode* where, CMixerNode* node);
    void Unlink(CMixerNode* node);
    // Unlinks the node, then deletes it.
    void Remove(CMixerNode* node);
    void FreeList();
    void UnlinkParentBlend(CMixerNode* node, unsigned char outer);
    // The leaf that plays Typed, or null.
    CMixerLeaf* FindLeaf(const CTypedChannel* typed) const;
    // Drops what a finished blend faded from. A blend there is unwound (UnlinkParentBlend); a
    // leaf is marked CHANNEL_STATE_AT_END, leaves the list and is deleted.
    void DropOutgoing(CMixerNode* outer);
    // The nodes head to tail, as a copy that survives changes to the list.
    std::vector<CMixerNode*> Snapshot() const;
    // Removes the nodes flagged with Remove.
    void RemoveFlagged();
};

// A node of a mixer list; a new node is unlinked and kept.
struct CMixerNode
{
    // The kind of node, in Type.
    enum NodeType : unsigned long
    {
        LEAF_NODE = 0,
        BLEND_NODE = 1,
        OVERLAY_NODE = 2
    };

    explicit CMixerNode(NodeType type) : Type(type) {}
    virtual ~CMixerNode() = default;

    // Advance by Dt; 1 means "finished".
    virtual unsigned long Tick(float dt) = 0;
    // Write this node's value into Out, popping any inputs it needs from Stack.
    virtual void Evaluate(float* out, MixerStack* stack) = 0;
    // Advance the sampled delta rate; blend and overlay nodes ignore Dt.
    virtual void UpdateDeltaRate(float dt) = 0;
    // Sample displacement into Out and return its address.
    virtual Vector* SampleDisplacement(Vector* out, float dt) = 0;

    bool IsRemove() const { return Remove != 0; }

    NodeType Type;
    CMixerNode* Prev = nullptr;
    CMixerNode* Next = nullptr;
    unsigned char Remove = 0;  // MixerWalkPlayback's third pass unlinks and frees these
};

// A typed channel in a mixer list, built by MixerBlendAttach.
struct CMixerLeaf : CMixerNode
{
    explicit CMixerLeaf(CTypedChannel* typed) : CMixerNode(LEAF_NODE), Typed(typed) {}

    CTypedChannel* Typed;

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// A fade between the two nodes before it, from the older to the newer, built by
// MixerBlendAttach and MixerWalkPlayback.
struct CMixerBlend : CMixerNode
{
    // A blend at time 0 over Duration. The pose members stay unset until SetPoseCurve.
    CMixerBlend(float duration, unsigned char flags)
        : CMixerNode(BLEND_NODE)
        , Time(0.0f)
        , Duration(duration)
        , InvDuration((float)(1.0 / (double)duration))
        , Flags(flags)
    {
    }

    float Time;
    float Duration;
    float InvDuration;
    // MIXER_FLAG_DROP_OUTGOING: drop the outgoing side when done (MixerWalkPlayback);
    // MIXER_FLAG_POSE: carry the root's position through the blend.
    unsigned char Flags;
    // The bound instance's position when the blend was attached
    Vector PoseStart;
    // The predecessor's SampleDisplacement over the duration, times InvDuration
    Vector PoseRate;
    // The new leaf's SampleDisplacement times InvDuration, minus PoseRate
    Vector PoseCtrl;

    // Rate and Predicted are displacements over the blend; both become per-unit-time rates, the
    // predicted one relative to Rate. Defined in Mixer.cpp.
    void SetPoseCurve(const Vector* rate, const Vector& predicted);

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;

private:
    // The two parts of Evaluate (Mixer.cpp).
    void ApplyPoseCurve(float* out, unsigned long axis) const;
    static void BlendOverlays(float* out, const struct CMixerOverlay* leftOverlay,
                              const struct CMixerOverlay* rightOverlay, float weight);
};

// The value the target had when the first blend was attached, replayed as the bottom of the
// stack.
struct CMixerOverlay : CMixerNode
{
private:
    unsigned long m_Count;    // floats Evaluate copies (1, 2, 3, 4 or 7; 0 = none)
    float m_Values[7];

public:
    explicit CMixerOverlay(const ChannelBinding* desc);

    unsigned long GetCount() const { return m_Count; }
    const float* GetValues() const { return m_Values; }

    // The position (values 0..2) and the orientation (values 3..6, w first) of a
    // position-quaternion overlay.
    void SetOverlayPos(const Vector* pos)
    {
        m_Values[0] = pos->x;
        m_Values[1] = pos->y;
        m_Values[2] = pos->z;
    }
    void SetOverlayQuat(const Quaternion& quat)
    {
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
    }
    void AddOverlayPos(const Vector* delta)
    {
        m_Values[0] = (float)((double)delta->x + m_Values[0]);
        m_Values[1] = (float)((double)delta->y + m_Values[1]);
        m_Values[2] = (float)((double)delta->z + m_Values[2]);
    }

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// The inner map's ordering.
struct AnimBindLess
{
    bool operator()(const ChannelBinding& left, const ChannelBinding& right) const;
};

using MixerDescMap = std::map<ChannelBinding, MixerList, AnimBindLess>;
// The outer key compares as a signed int.
using MixerKeyMap = std::map<long, MixerDescMap>;

// Playback value: track channels, root instance, longest channel and retained script.
struct AnimPlayback
{
    AnimNameEntry* Name;                 // set by CloneTypedChannels
    EngineInstance* Root;                // INVALID_INSTANCE until BindTracks binds it
    // The channels CloneTypedChannels created, one per track, minus the ones BindTracks failed
    // to bind.
    std::vector<CTypedChannel*> Typed;
    CTypedChannel* LongestTyped;          // set by BindTracks, null when none bound
    CAnimScript* Script;                  // set by PlayScript

    // The unbound record: no name, root -1, no longest channel, no script.
    void Init()
    {
        Name = nullptr;
        Root = INVALID_INSTANCE;
        LongestTyped = nullptr;
        Script = nullptr;
    }

    // Playback overlay writers (Mixer.cpp). Inner is the playback root's entry in the
    // mixer map (MixerFindKey on Root).
    void WriteOverlayPos(const Vector* pos, MixerDescMap* inner);
    void AddOverlayPos(const Vector* delta, MixerDescMap* inner);

    // Defined in Anim.cpp.
    void FreeTyped();

    // Defined in Anim.cpp.
    void CloneTypedChannels(AnimNameEntry* entry);

    // True when none of the sampled channels belongs to a mixer.
    unsigned long FilterTyped(IChannel* filter);

    // Defined in Anim.cpp.
    unsigned long HasTyped(void* object);

    // Defined in Anim.cpp.
    unsigned long TouchMappedTyped(Vector* outPos, Vector* outSampledPos);

    // Defined in Anim.cpp.
    void StopTyped();

    // Defined in Anim.cpp.
    void ApplyTyped();

    // Defined in Anim.cpp.
    unsigned long EvalTyped(unsigned long flags, float start, float speed,
                            unsigned long blendDurationBits, unsigned long scaleBits,
                            unsigned long translationScaleBits, const ::Transform* transform);

    // Defined in Anim.cpp.
    unsigned long EvalStoredTyped();

    // Defined in Anim.cpp.
    CTypedChannel* FindTypedByBinding(const ChannelBinding* binding);

    // Defined in Anim.cpp.
    void SetTypedTime(float time);

    // Current time of the longest bound channel, or -1 if none bound.
    float StoredDuration();

    void WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner);

    // Discard the channels that cannot bind to the target.
    void BindTracks(EngineInstance* root, void* sink, void* sinkContext);
};

// Playback id -> record. The key compares signed.
using AnimPlaybackMap = std::map<long, AnimPlayback>;

// Animation exposes four facets sharing the aggregate's controlling unknown.
struct CAnimation2Facet : IAnimation2
{
    unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) override;
    unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID, const Matrix* extra) override;
    unsigned long DACOM_API AddOverlayPos(unsigned long playbackID, const Vector* delta) override;
};

// The IChannel facet of CAnimationObject.
struct CAnimationChannelFacet : IChannel
{
    unsigned long DACOM_API CreateTyped(void* owner, unsigned long type,
                                   const ChannelBinding* binding, long mixerKey) override;
    unsigned long DACOM_API CreateFromObject(void* object, const ChannelBinding* binding, long mixerKey) override;
    unsigned long DACOM_API Destroy(unsigned long key) override;
    unsigned long DACOM_API GetObject(unsigned long key, void** out) override;
    unsigned char DACOM_API Play(unsigned long key, const ChannelPlayHeader* header) override;
    unsigned char DACOM_API StopGraph(unsigned long key) override;
    float DACOM_API GetTime(unsigned long key) override;
    unsigned char DACOM_API SetTime(unsigned long key, float time) override;
    Genresult DACOM_API SetUser(unsigned long key, unsigned long user) override;
    float DACOM_API GetUser(unsigned long key) override;
    Genresult DACOM_API SetOverlayPos(unsigned long key, const Vector* pos) override;
    Genresult DACOM_API SetOverlayExtra(unsigned long key, const Matrix* extra) override;
    unsigned char DACOM_API InMixer(unsigned long key) override;
    ChannelBinding* DACOM_API GetBinding(ChannelBinding* out, unsigned long key) override;
    Genresult DACOM_API AddOverlayPos(unsigned long key, const Vector* delta) override;
    Genresult DACOM_API GetMapped(unsigned long key, unsigned char* out) override;
};

struct CAnimationObject : CAnimation2Facet, IAggregateComponent, CAnimationChannelFacet, IRootData
{
private:
    // The next playback id, starting at ANIM_FIRST_PLAYBACK_ID.
    unsigned long m_NextPlaybackID = ANIM_FIRST_PLAYBACK_ID;
    // Destroyed in reverse order: the mixers, then the channels, then the playbacks.
    AnimPlaybackMap m_Playbacks;
    TypedChannelSet m_Channels;
    MixerKeyMap m_Mixers;
    IDAComponent* m_Controller;    // the aggregating outer (EngineComponentDesc::Outer) or &m_Inner
    InnerUnknown<CAnimationObject> m_Inner;

public:
    // The inner unknown's interface table.
    static const InterfaceEntry INNER_IIDS[];

    explicit CAnimationObject(IDAComponent* outer);
    // Frees the handle list and the mixer nodes; the members go after.
    ~CAnimationObject();
    IDAComponent* GetInnerUnknown() { return &m_Inner; }
    TypedChannelSet* GetChannels() { return &m_Channels; }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    void* DACOM_API OpenScript(IFileSystem* fileSystem) override;
    Genresult DACOM_API CloseScript(void* script) override;
    float DACOM_API GetScriptDuration(unsigned long playbackID) override;
    float DACOM_API GetNamedDuration(void* script, const char* name) override;
    Genresult DACOM_API EnumScriptNames(AnimNameProc callback, void* script, void* context) override;
    Genresult DACOM_API FindScriptName(AnimChannelProc callback, void* script, const char* name,
                                        void* context) override;
    unsigned long DACOM_API PlayScript(void* script, InstanceIndex root, const char* name, void* sink,
                                         void* sinkContext) override;
    Genresult DACOM_API DestroyScript(unsigned long playbackID) override;
    unsigned long DACOM_API EvalPlayback(unsigned long playbackID, unsigned long flags, float time,
                                         float speed, void* blendDuration, void* scale,
                                         void* translationScale, const Transform* xform) override;
    unsigned long DACOM_API EvalStored(unsigned long playbackID) override;
    unsigned long DACOM_API ApplyChannels(unsigned long playbackID) override;
    unsigned long DACOM_API StopPlayback(unsigned long playbackID) override;
    unsigned long DACOM_API StopChannels(unsigned long playbackID, void* time) override;
    float DACOM_API GetStoredDuration(unsigned long playbackID) override;
    unsigned long DACOM_API FilterObjects(unsigned long playbackID) override;
    unsigned long DACOM_API HasObject(unsigned long playbackID, void* object) override;
    unsigned long DACOM_API TouchMapped(unsigned long playbackID, Vector* outPos,
                                        Vector* outSampledPos) override;
    unsigned long DACOM_API GetFirstInstanceField(unsigned long playbackID, unsigned long* out) override;
    unsigned long DACOM_API GetPlaybackRootHeight(unsigned long playbackID, float* out) override;
    unsigned long DACOM_API GetNamedRootHeight(void* script, const char* name, float* out) override;
    unsigned long DACOM_API FindObject(unsigned long playbackID, const ChannelBinding* binding) override;
    void DACOM_API MixerWalk(unsigned long key, float dt) override;  // Mixer.cpp
    unsigned long DACOM_API MixerWalkAll(float dt) override;                  // Mixer.cpp
    void* DACOM_API CreateEmptyScript() override;
    unsigned long DACOM_API AddScriptNames(void* script, IFileSystem* fileSystem, const char** names,
                                           int count) override;
    unsigned long DACOM_API RemoveScriptNames(void* script, const char** names, int count) override;
    unsigned long DACOM_API EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem, void* context) override;
    unsigned long DACOM_API HasScriptName(void* script, const char* name) override;
    unsigned long DACOM_API GetScriptNameCount(void* script, unsigned long* out) override;
    unsigned long DACOM_API EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                         void* context) override;
    unsigned long DACOM_API RegisterHandle(unsigned long key) override;
    unsigned long DACOM_API HasHandle(unsigned long key, unsigned char* out) override;
    unsigned long DACOM_API UnregisterHandle(unsigned long key) override;

    // IAggregateComponent.
    Genresult DACOM_API Initialize() override;
    // IRootData.
    unsigned char DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos, unsigned long flags,
                                 float time, float speed, void* blendDuration, void* scale,
                                 float translationScale) override;

    // Mixer maps on the Animation object (Mixer.cpp).
    MixerDescMap* MixerFindKey(long key);
    MixerDescMap* MixerFindOrAddKey(long key);
    void MixerDestroyAll();                           // the mixer nodes, for the destructor
    // Does not read this.
    void MixerWalkPlayback(const ChannelBinding* desc, MixerList* list, float dt);
    void WalkDescMap(MixerDescMap* inner, float dt);
    MixerDescMap::iterator FindOrAddList(CTypedChannel* typed);
    void MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags);
    void MixerUnbindTyped(CTypedChannel* typed);

    // Playbacks and channels (AnimationObject.cpp). The facet classes call them, so they
    // are public.
    // Borrowed from m_Playbacks until DestroyScript removes the entry.
    AnimPlayback* FindPlayback(unsigned long playbackID);
    // The shared tail IChannel::CreateTyped and CreateFromObject inline.
    unsigned long BindAndInsertChannel(CTypedChannel* typed, const ChannelBinding* binding, long mixerKey,
                                       unsigned char freeOnRefusal);
    // The channel-set lookup the IChannel methods inline: the channel whose pointer is Key, or
    // null for the key 0xFFFFFFFF or a key not in the set.
    CTypedChannel* FindTypedChannel(unsigned long key);
};
