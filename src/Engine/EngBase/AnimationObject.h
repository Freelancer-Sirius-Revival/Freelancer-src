// The Animation component: animation tracks and names, CAnimScript, the bind and play
// records, the mixer nodes and stacks, the playbacks, the animation facets and
// CAnimationObject.
//
// Not standalone: it relies on the types and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class AnimationObject.

#pragma once

#include "EngBaseInternal.h"

// A copy adds a reference to the channel and duplicates the names.
struct AnimTrack
{
    struct CChannelArchetypeObject* Channel = nullptr;
    unsigned long ParentCRC = 0;
    unsigned long ChildCRC = 0;
    char* ParentName = nullptr;                        // allocated with malloc
    char* ChildName = nullptr;

    AnimTrack() = default;
    AnimTrack(const AnimTrack& other);
    ~AnimTrack();
    AnimTrack& operator=(const AnimTrack&) = delete;

    void LoadChannelNode(IFileSystem* fileSystem);
};

// One animation of a script.
struct AnimNameEntry
{
    // The channel archetype with the longest duration, with a reference.
    struct CChannelArchetypeObject* LongestChannel = nullptr;
    bool RootHeightValid = false;
    // In the "Root height" file; valid when RootHeightValid is set.
    float RootHeight = 0.0f;
    char* Name = nullptr;                    // allocated with _strdup
    std::vector<AnimTrack> Tracks;          // in file order

    AnimNameEntry() = default;
    ~AnimNameEntry();
    AnimNameEntry(const AnimNameEntry&) = delete;
    AnimNameEntry& operator=(const AnimNameEntry&) = delete;

    void LoadScriptMaps(const char* name, IFileSystem* fileSystem);

private:
    void ReadRootHeight(IFileSystem* fileSystem, int findHandle, const char* fileName);
    void LoadMapTrack(IFileSystem* mapFs, const char* mapName, float* bestDuration);
};

// The key is the CRC of the name. Enumeration visits the keys in ascending unsigned order.
using AnimNameMap = std::map<unsigned long, AnimNameEntry>;

// An IAnimation script handle.
class CAnimScript
{
public:
    virtual unsigned long DACOM_API AddRef();
    virtual unsigned long DACOM_API Release();

    AnimNameMap Names;
    unsigned long RefCount = 1;

protected:
    ~CAnimScript() = default;
};

CAnimScript* const INVALID_ANIM_SCRIPT = reinterpret_cast<CAnimScript*>((ptrdiff_t)-1);

#include "TypedChannel.h"

struct CMixerNode;
struct CMixerLeaf;

// The nodes of one mixer list during its evaluation, head first.
struct MixerStack
{
private:
    std::vector<CMixerNode*> m_Nodes;

public:
    unsigned long GetCount() const { return (unsigned long)m_Nodes.size(); }

    void Push(CMixerNode* node);
    CMixerNode* Pop();
    void Evaluate(float* out);
};

// The nodes that play on one bind target, oldest first.
struct MixerList
{
    CMixerNode* Head;
    CMixerNode* Tail;
    unsigned long Count;
    float BlendDuration;

    void Reset()
    {
        Head = nullptr;
        Tail = nullptr;
        Count = 0;
        BlendDuration = 0.0f;
    }

    void Append(CMixerNode* node);
    void InsertBefore(CMixerNode* where, CMixerNode* node);
    void Unlink(CMixerNode* node);
    // Unlinks and deletes the node.
    void Remove(CMixerNode* node);
    void FreeList();
    void UnlinkParentBlend(CMixerNode* node, bool outer);
    // The leaf that plays typed, or null.
    CMixerLeaf* FindLeaf(const CTypedChannel* typed) const;
    // Removes what a finished blend faded from. A leaf there is marked CHANNEL_STATE_AT_END and
    // deleted; a blend is dissolved (UnlinkParentBlend).
    void DropOutgoing(CMixerNode* outer);
    // A copy of the list, head to tail, for loops that change the list.
    std::vector<CMixerNode*> Snapshot() const;
    // Removes the nodes with Remove set.
    void RemoveFlagged();
};

struct CMixerNode
{
    enum NodeType : unsigned long
    {
        LEAF_NODE = 0,
        BLEND_NODE = 1,
        OVERLAY_NODE = 2
    };

    explicit CMixerNode(NodeType type) : Type(type) {}
    virtual ~CMixerNode() = default;

    // Advances by dt; true when finished.
    virtual bool Tick(float dt) = 0;
    // Writes the node's value to out. Inputs are popped from the stack.
    virtual void Evaluate(float* out, MixerStack* stack) = 0;
    // Writes the displacement over dt to out and returns out.
    virtual Vector* SampleDisplacement(Vector* out, float dt) = 0;

    bool IsRemove() const { return Remove; }

    NodeType Type;
    CMixerNode* Prev = nullptr;
    CMixerNode* Next = nullptr;
    bool Remove = false;  // deleted at the end of MixerWalkPlayback
};

// Plays a typed channel.
struct CMixerLeaf : CMixerNode
{
    explicit CMixerLeaf(CTypedChannel* typed) : CMixerNode(LEAF_NODE), Typed(typed) {}

    CTypedChannel* Typed;

    bool Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// A fade between the two nodes before it, from the older to the newer.
struct CMixerBlend : CMixerNode
{
    // The pose members stay unset until SetPoseCurve.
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
    // MIXER_FLAG_DROP_OUTGOING: remove the outgoing side when done.
    // MIXER_FLAG_POSE: carry the root's position through the blend.
    unsigned char Flags;
    // The bound instance's position when the blend was attached.
    Vector PoseStart;
    // The predecessor's displacement over the blend, per unit of time.
    Vector PoseRate;
    // The new leaf's displacement over the blend, per unit of time, minus PoseRate.
    Vector PoseCtrl;

    // Both arguments are displacements over the whole blend.
    void SetPoseCurve(const Vector* rate, const Vector& predicted);

    bool Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;

private:
    void ApplyPoseCurve(float* out, unsigned long axis) const;
    static void BlendOverlays(float* out, const struct CMixerOverlay* leftOverlay,
                              const struct CMixerOverlay* rightOverlay, float weight);
};

// The target's value when the first blend was attached. The bottom of the stack.
struct CMixerOverlay : CMixerNode
{
private:
    unsigned long m_Count;    // number of floats in use: 1, 2, 3, 4 or 7; 0 = none
    float m_Values[MIX_KIND_POS_QUAT];

public:
    explicit CMixerOverlay(const ChannelBinding* desc);

    unsigned long GetCount() const { return m_Count; }
    const float* GetValues() const { return m_Values; }

    // A position-quaternion overlay holds the position in 0..2 and the orientation in 3..6, w first.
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

    bool Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

struct AnimBindLess
{
    bool operator()(const ChannelBinding& left, const ChannelBinding& right) const;
};

using MixerDescMap = std::map<ChannelBinding, MixerList, AnimBindLess>;
// Sorted by the key as a signed number.
using MixerKeyMap = std::map<long, MixerDescMap>;

// One playing instance of an animation.
struct AnimPlayback
{
    AnimNameEntry* Name;
    EngineInstance* Root;                // INVALID_INSTANCE until BindTracks
    // Owned. One per track, without those that BindTracks could not bind.
    std::vector<CTypedChannel*> Typed;
    CTypedChannel* LongestTyped;          // null when no channel is bound
    CAnimScript* Script;                  // with a reference

    // Inner is the entry of Root in the mixer map (MixerFindKey).
    void WriteOverlayPos(const Vector* pos, MixerDescMap* inner);
    void AddOverlayPos(const Vector* delta, MixerDescMap* inner);

    void FreeTyped();

    void CloneTypedChannels(AnimNameEntry* entry);

    // True when none of the sampled channels belongs to a mixer.
    bool FilterTyped(IChannel* filter);

    bool HasTyped(const void* object);

    bool TouchMappedTyped(Vector* outPos, Vector* outSampledPos);

    void StopTyped();

    void ApplyTyped();

    unsigned long EvalTyped(unsigned long flags, float start, float speed,
                            float blendDuration, float scale,
                            float translationScale, const ::Transform* transform);

    unsigned long EvalStoredTyped();

    CTypedChannel* FindTypedByBinding(const ChannelBinding* binding);

    void SetTypedTime(float time);

    // The current time of the longest bound channel, or -1 when none is bound.
    float StoredDuration();

    void WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner);

    // Deletes the channels that cannot be bound.
    void BindTracks(EngineInstance* root, void* sink, void* sinkContext);
};

// Sorted by the playback id as a signed number.
using AnimPlaybackMap = std::map<long, AnimPlayback>;

// The IAnimation2 facet of CAnimationObject.
struct CAnimation2Facet : IAnimation2
{
    unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) override;
    unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID, const Matrix* extra) override;
    unsigned long DACOM_API AddOverlayPos(unsigned long playbackID, const Vector* delta) override;
};

struct CAnimationChannelFacet : IChannel
{
    unsigned long DACOM_API CreateTyped(void* owner, unsigned long type,
                                   const ChannelBinding* binding, long mixerKey) override;
    unsigned long DACOM_API CreateFromObject(void* object, const ChannelBinding* binding, long mixerKey) override;
    unsigned long DACOM_API Destroy(unsigned long key) override;
    unsigned long DACOM_API GetObject(unsigned long key, void** out) override;
    bool DACOM_API Play(unsigned long key, const ChannelPlayHeader* header) override;
    bool DACOM_API StopGraph(unsigned long key) override;
    float DACOM_API GetTime(unsigned long key) override;
    bool DACOM_API SetTime(unsigned long key, float time) override;
    Genresult DACOM_API SetUser(unsigned long key, float scale) override;
    float DACOM_API GetUser(unsigned long key) override;
    Genresult DACOM_API SetOverlayPos(unsigned long key, const Vector* pos) override;
    Genresult DACOM_API SetOverlayExtra(unsigned long key, const Matrix* extra) override;
    bool DACOM_API InMixer(unsigned long key) override;
    ChannelBinding* DACOM_API GetBinding(ChannelBinding* out, unsigned long key) override;
    Genresult DACOM_API AddOverlayPos(unsigned long key, const Vector* delta) override;
    Genresult DACOM_API GetMapped(unsigned long key, bool* out) override;
};

struct CAnimationObject : CAggregatedComponent<CAnimationObject, CAnimation2Facet, IAggregateComponent,
                                               CAnimationChannelFacet, IRootData>
{
private:
    unsigned long m_NextPlaybackID = ANIM_FIRST_PLAYBACK_ID;
    // The order matters for destruction: first the mixers, then the channels, then the playbacks.
    AnimPlaybackMap m_Playbacks;
    TypedChannelSet m_Channels;
    MixerKeyMap m_Mixers;

public:
    // IAnimation2, IAnimation, IChannel, IRootData and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    // Frees the handle list and the mixer nodes; the members go after.
    ~CAnimationObject();
    TypedChannelSet* GetChannels() { return &m_Channels; }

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
                                         float speed, float blendDuration, float scale,
                                         float translationScale, const Transform* xform) override;
    unsigned long DACOM_API EvalStored(unsigned long playbackID) override;
    unsigned long DACOM_API ApplyChannels(unsigned long playbackID) override;
    unsigned long DACOM_API StopPlayback(unsigned long playbackID) override;
    unsigned long DACOM_API StopChannels(unsigned long playbackID, float time) override;
    float DACOM_API GetStoredDuration(unsigned long playbackID) override;
    bool DACOM_API FilterObjects(unsigned long playbackID) override;
    bool DACOM_API HasObject(unsigned long playbackID, const void* object) override;
    bool DACOM_API TouchMapped(unsigned long playbackID, Vector* outPos,
                               Vector* outSampledPos) override;
    bool DACOM_API GetFirstInstanceField(unsigned long playbackID, unsigned long* out) override;
    bool DACOM_API GetPlaybackRootHeight(unsigned long playbackID, float* out) override;
    bool DACOM_API GetNamedRootHeight(void* script, const char* name, float* out) override;
    unsigned long DACOM_API FindObject(unsigned long playbackID, const ChannelBinding* binding) override;
    void DACOM_API MixerWalk(unsigned long key, float dt) override;
    unsigned long DACOM_API MixerWalkAll(float dt) override;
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
    unsigned long DACOM_API HasHandle(unsigned long key, bool* out) override;
    unsigned long DACOM_API UnregisterHandle(unsigned long key) override;
    InstanceIndex DACOM_API GetPlaybackRoot(unsigned long playbackID) override;

    Genresult DACOM_API Initialize() override;
    bool DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos, unsigned long flags,
                        float time, float speed, float blendDuration, float scale,
                        float translationScale) override;

    MixerDescMap* MixerFindKey(long key);
    MixerDescMap* MixerFindOrAddKey(long key);
    void MixerDestroyAll();                           // deletes the mixer nodes
    void MixerWalkPlayback(const ChannelBinding* desc, MixerList* list, float dt);
    void WalkDescMap(MixerDescMap* inner, float dt);
    MixerDescMap::iterator FindOrAddList(CTypedChannel* typed);
    void MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags);
    void MixerUnbindTyped(CTypedChannel* typed);

    // The result is valid until DestroyScript removes the playback.
    AnimPlayback* FindPlayback(unsigned long playbackID);
    unsigned long BindAndInsertChannel(CTypedChannel* typed, const ChannelBinding* binding, long mixerKey);
    // The channel whose pointer is key, or null.
    CTypedChannel* FindTypedChannel(unsigned long key);
};
