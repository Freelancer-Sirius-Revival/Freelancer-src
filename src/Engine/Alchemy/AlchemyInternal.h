// Internal types of the effects module: property sets, the reader of .ale files, IGenericFx (the
// interface of the effect nodes) and the ramp interfaces. The interfaces that other modules use are
// in src/include/Alchemy/Alchemy.h.
//
// Retail: alchemy.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Alchemy/Alchemy.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace AlchemyImpl
{
    using ::ALERec16;
    using ::ALERec8;
    using ::IFxEffectArchetype;
    using ::IAlchemy;
    using ::IFxRuntime;
    using ::IFxEffectLibrary;
    using ::IFxEffect;

    // What CFXEffectLibrary::CreateEffect passes to IFxEffect::Initialize. Size is that of a
    // ComponentDesc.
    struct FXEffectCreateDesc : ComponentDesc
    {
        IFxEffectArchetype* Archetype;
        IDAComponent* RootParent;
    };

    struct IGenericFx;
    class CGenericFXObjectBase;
}

namespace AlchemyImpl
{
    struct IAnimatedTransform;
    struct INestedSingleRamp;
    struct IRampColorRamp;
    struct IRampSingle;
    struct IRampColor;
    struct IFxAnimatedSingle;
}

namespace AlchemyImpl
{
    // An owning interface reference: AddRef when it is made from a pointer or copied, Release when it is reset,
    // overwritten or destroyed. A function that hands out a reference writes it into Pointer of an empty one.
    template <typename InterfaceType>
    struct ComReference
    {
        ComReference() = default;
        explicit ComReference(InterfaceType* value) : Pointer(value)
        {
            if (Pointer != nullptr)
                Pointer->AddRef();
        }
        ComReference(const ComReference& other) : ComReference(other.Pointer) {}
        ComReference(ComReference&& other) noexcept : Pointer(std::exchange(other.Pointer, nullptr)) {}
        ~ComReference() { Reset(); }

        ComReference& operator=(ComReference other) noexcept
        {
            std::swap(Pointer, other.Pointer);
            return *this;
        }

        InterfaceType* operator->() const { return Pointer; }

        void Reset()
        {
            if (Pointer != nullptr)
            {
                Pointer->Release();
                Pointer = nullptr;
            }
        }

        InterfaceType* Pointer = nullptr;
    };
}

// NodePropertySet.h includes this header and needs the declarations above.
#include "NodePropertySet.h"

namespace AlchemyImpl
{
    // CAppearanceRampDescriptor::Flags. A bit has a meaning only in the classes named beside it.
    // The names are those of the .ale properties.
    enum AppearanceFlag : unsigned long
    {
        APP_FLAG_TRI_TEXTURE = 0x1,                  // BasicApp_TriTexture (basic)
        APP_FLAG_CENTER_ON_POS = 0x1,                 // RectApp_CenterOnPos (rect)
        APP_FLAG_QUAD_TEXTURE = 0x2,                 // BasicApp_QuadTexture (basic, beam)
        APP_FLAG_MOTION_BLUR = 0x4,                  // BasicApp_MotionBlur (basic, rect)
        APP_FLAG_USE_COMMON_TEX_FRAME = 0x8,           // BasicApp_UseCommonTexFrame
        APP_FLAG_VIEWING_ANGLE_FADE = 0x10,           // RectApp_ViewingAngleFade (rect, perp)
        APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE = 0x40,   // RectApp_ViewingAngleFade (oriented)
        APP_FLAG_BEAM_DUPE_FIRST_PARTICLE = 0x100,     // BeamApp_DupeFirstParticle
        APP_FLAG_BEAM_DISABLE_PLACE_HOLDER = 0x200,    // BeamApp_DisablePlaceHolder
        APP_FLAG_BEAM_LINE_APPEARANCE = 0x400,        // BeamApp_LineAppearance
        APP_FLAG_FLIP_TEX_U = 0x1000,                 // BasicApp_FlipTexU
        APP_FLAG_FLIP_TEX_V = 0x2000                  // BasicApp_FlipTexV
    };

    // CFXParticleAppearancePropertySet::m_Flags.
    enum ParticleAppearanceFlag : unsigned long
    {
        PARTICLE_FLAG_USE_DYNAMIC_ROTATION = 0x1, // ParticleApp_UseDynamicRotation
        PARTICLE_FLAG_SMOOTH_ROTATION = 0x2      // ParticleApp_SmoothRotation
    };

    class CAppearanceRampDescriptor : public CFXAppearancePropertySet
    {
    public:
        CAppearanceRampDescriptor();
        ~CAppearanceRampDescriptor() override;

        unsigned long Flags;
        // The CRC of BasicApp_TexName. The name itself is not kept; the property reads as "???".
        unsigned long TextureCRC;
        // BasicApp_BlendInfo: source and destination blend factor (D3DBLEND).
        unsigned long BlendInfo[2];
        INestedSingleRamp* AlphaRamp;
        IRampColorRamp* ColorRamp;
        INestedSingleRamp* SizeRamp;           // size or scale
        INestedSingleRamp* TexFrameRamp;       // the texture frame of one particle
        INestedSingleRamp* CommonTexFrameRamp; // the texture frame that all particles share
        // Null in a class that does not use them.
        INestedSingleRamp* RotationRamp;
        INestedSingleRamp* AspectRamp;
        INestedSingleRamp* LengthRamp;
        INestedSingleRamp* WidthRamp;
        INestedSingleRamp* HeightRamp;
        IAnimatedTransform* LocalTransform;
    };

    // The set of CFXParticleAppearance.
    class CFXParticleAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXParticleAppearancePropertySet();

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) const override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

    public:
        const FXHashedName& GetLifeName() const { return m_LifeName; }
        const FXHashedName& GetDeathName() const { return m_DeathName; }
        unsigned long GetFlags() const { return m_Flags; }

    private:
        FXHashedName m_LifeName;
        FXHashedName m_DeathName;
        unsigned long m_Flags;
    };

    // The set of CFXMeshAppearance.
    class CFXMeshAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXMeshAppearancePropertySet();

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) const override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        unsigned long MeshID;
        FXHashedName MeshName;
        unsigned char UseParticleTransform;
        ComReference<IAnimatedTransform> ParticleTransform;
    };

    // One folder or file of a .ale file, open for reading or writing. The file system is borrowed.
    struct ALEChunk
    {
    public:
        void SetFilesys(IFileSystem* value) { m_Filesys = value; }

    private:
        IFileSystem* m_Filesys;
        unsigned long m_Handle;

    public:
        ALEChunk() : m_Filesys(nullptr), m_Handle(NO_FILE_HANDLE) {}
        ALEChunk(const ALEChunk&) = delete;
        ALEChunk& operator=(const ALEChunk&) = delete;
        ~ALEChunk() { CloseChunk(); }

        int OpenNode(const char* name);

        void CreateNode(const char* name);

        bool OpenChunk(IFileSystem* fs, const char* name, bool write);

        void CloseChunk();

        int ReadBytes(void* buffer, unsigned long size);

        int WriteBytes(const void* buffer, unsigned long size);

        // Skips the padding byte of a string with an odd length. Returns the result of the last
        // read.
        int ReadString(char* buffer, unsigned long maxChars);

        // A 16-bit length with the terminator, or 0 for an empty string, the characters, and a
        // padding byte when the length is odd.
        int WriteString(const char* text);
    };

    // IGenericFx::GetNodeFlags and SetNodeFlags.
    enum FXNodeFlag : unsigned long
    {
        NODE_FLAG_LIFETIME_OVER = 0x1,   // the age is above the duration
        NODE_FLAG_SKIP_NODE_ANIM = 0x2,   // Node_Transform is not evaluated
        NODE_FLAG_LOCAL_XFORM_SET = 0x4,  // the local transform was set from outside
        NODE_FLAG_WORLD_XFORM_SET = 0x8,  // the world transform was set from outside; it lasts for one compose
        NODE_FLAG_DEAD = 0x80000000    // IsNodeDead
    };

    // The start values of one particle, as an emitter hands them to its appearance.
    struct ParticleSpawn
    {
        Vector Pos;
        Vector Vel;
    };

    // The interface of the nodes: emitters, appearances, fields and groups. Their properties are
    // reached through GetPropertySet.
    struct IGenericFx : IDAComponent
    {
        // The new node shares the property set of this one.
        virtual Genresult DACOM_API CloneNode(IDAComponent** out) = 0;
        // dt is not used.
        virtual Genresult DACOM_API ComposeNodeTransform(float dt, const Transform* parent) = 0;
        virtual Genresult DACOM_API UpdateNode(float dt) = 0;
        virtual Genresult DACOM_API DrawOrEnqueue() = 0;
        // Only the low byte of the result counts.
        virtual Genresult DACOM_API IsNodeDead() const = 0;
        virtual Genresult DACOM_API GetNodeFlags(unsigned long* out) = 0;
        // An emitter that dies also releases its hold on its appearance (ReleaseEmitterRef).
        virtual Genresult DACOM_API SetNodeFlags(unsigned long flags) = 0;
        virtual IDAComponent* DACOM_API GetAttachParent() const = 0;
        virtual IDAComponent* DACOM_API GetFirstChild() const = 0;
        virtual IDAComponent* DACOM_API GetPrevSibling() const = 0;
        virtual IDAComponent* DACOM_API GetNextSibling() = 0;
        virtual int DACOM_API GetSortKey() const = 0;
        // index: FX_TRANSFORM_WORLD or FX_TRANSFORM_LOCAL; GR_INVALID_PARMS for any other. A
        // transform that was set is kept by the compose, the world transform for one frame.
        // GetNodeTransform returns the address of the node's own transform.
        virtual Genresult DACOM_API SetNodeTransform(unsigned long index,
                                                     const Transform* source) = 0;
        virtual Genresult DACOM_API GetNodeTransform(unsigned long index,
                                                     Transform** outSlot) = 0;
        // Adds dt to the age. Sets NODE_FLAG_LIFETIME_OVER once the age is above the duration.
        virtual Genresult DACOM_API TickLifetime(float dt) = 0;
        virtual Genresult DACOM_API SetParent(IDAComponent* parent) = 0;
        virtual Genresult DACOM_API SetFirstChild(IDAComponent* child) = 0;
        virtual Genresult DACOM_API SetPrevSibling(IDAComponent* prev) = 0;
        virtual Genresult DACOM_API SetNextSibling(IDAComponent* next) = 0;
        // The outer time is the first argument of every ramp of ramps.
        virtual Genresult DACOM_API GetNodeOuterTime(float* out) = 0;
        virtual Genresult DACOM_API SetNodeOuterTime(float outerTime) = 0;
        virtual Genresult DACOM_API GetNodeAge(float* out) = 0;
        virtual Genresult DACOM_API SetNodeAge(float age) = 0;
        virtual Genresult DACOM_API GetSubtreeDuration(float* outSeconds) = 0;
        virtual Genresult DACOM_API SetNodeDuration(float value) = 0;
        // The class name, such as "FLBeamField".
        virtual const char* DACOM_API GetFXFactoryName() const = 0;
        // The name belongs to the property set, which clones share.
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetInstanceName(const char** out) const = 0;
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;
        // *out receives a reference.
        virtual Genresult DACOM_API GetPropertySet(IFxNodePropertySet** out) const = 0;
        // The second argument of the LOD curves; 1.0 at first.
        virtual Genresult DACOM_API GetNodeLODInput(float* out) = 0;
        virtual Genresult DACOM_API SetNodeLODInput(float lodInput) = 0;
        // GR_NOT_IMPLEMENTED for a node without a sphere.
        virtual Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) = 0;
        virtual Genresult DACOM_API GetIsAppearance(unsigned char* out) = 0;
        virtual Genresult DACOM_API GetIsEmitter(unsigned char* out) = 0;
        virtual Genresult DACOM_API GetIsField(unsigned char* out) = 0;
        virtual Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) = 0;
        // Fields: ends what BeginField began.
        virtual Genresult DACOM_API EndField() = 0;
        // Appearances: adds the particles to the draw that BeginBatchedDraw of the first appearance
        // in the batch list has begun.
        virtual Genresult DACOM_API FillBatchedGeometry() = 0;
        virtual Genresult DACOM_API AssociateField(IDAComponent* field) = 0;
        virtual Genresult DACOM_API RemoveField(IDAComponent const* field) = 0;
        // Appearances: begins every associated field. The emitter calls it before it spawns
        // particles, and EndFields after that.
        virtual Genresult DACOM_API BeginFields() = 0;
        // Negative when the fields kill the particle in its first frame. Such a particle is not
        // spawned.
        virtual Genresult DACOM_API TestParticleSpawn(const ParticleSpawn* spawn, float age,
                                                      float duration) = 0;
        // age can be above 0 for a particle that was due within the frame.
        virtual Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age,
                                                  float duration) = 0;
        virtual Genresult DACOM_API EndFields() = 0;
        // How many living emitters feed the appearance. It expires only when there are none and it
        // has no particles.
        virtual Genresult DACOM_API AddEmitterRef() = 0;
        virtual Genresult DACOM_API ReleaseEmitterRef() = 0;
        virtual Genresult DACOM_API GetLiveInstanceCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetQueuedVertCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetAssociatedFieldCount(unsigned long* out) = 0;
        // *out receives a reference. An index that is too high gives GR_GENERIC and leaves *out as
        // it is.
        virtual Genresult DACOM_API GetAssociatedFieldAt(unsigned long index,
                                                        IDAComponent** out) const = 0;
        virtual Genresult DACOM_API SetLiveInstanceCount(unsigned long count) = 0;
        // Fields: prepares the pass over the particles of appearance.
        virtual void DACOM_API BeginField(IDAComponent* appearance) = 0;
        virtual void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) = 0;
        virtual IDAComponent* DACOM_API GetAssociatedField() const = 0;
        // Null for a node that is no billboard appearance. Adds no reference.
        virtual const CAppearanceRampDescriptor* DACOM_API GetAppearanceRampDescriptor() const = 0;

        // The same value as the outer time of the node.
        virtual float DACOM_API GetAppearanceOuterTime() const = 0;
        virtual Genresult DACOM_API SetAppearanceOuterTime(float time) = 0;

        virtual Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                            float duration) = 0;

        // Appearances with a batch list: the first one in the list begins and ends the draw for all
        // of them. The counts are the sums over the list.
        virtual Genresult DACOM_API BeginBatchedDraw(unsigned long verts,
                                                     unsigned long indices) = 0;
        virtual Genresult DACOM_API EndBatchedDraw() = 0;
    };

    // ---- Keyed ramps ----------------------------------------------------------------------
    // The keys are ordered by time; a new key comes after the keys of the same time.

    // "FxRampSingle".
    struct IRampSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampSingle* other) = 0;
        virtual int DACOM_API AddKey(float time, const float* value) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // "FxRampColor". A packed colour is 0x00RRGGBB.
    struct IRampColor : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampColor* other) = 0;
        virtual int DACOM_API AddKey(float time, const float* rgb) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual float* DACOM_API EvalRGB(float* out, float time) = 0;
        virtual unsigned long DACOM_API EvalPacked(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyRGB(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyRGB(int index, const float* rgb) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual int DACOM_API AddKeyPacked(float time, const unsigned long* packed) = 0;
        virtual Genresult DACOM_API GetKeyPacked(int index, unsigned long* out) = 0;
        virtual Genresult DACOM_API SetKeyPacked(int index,
                                                 const unsigned long* packed) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // A ramp whose key values are ramps themselves: the children are evaluated at the inner time,
    // and the results are blended at the outer time. A child must be of the class that
    // GetKeyFactoryName names.
    struct INestedSingleRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(INestedSingleRamp* other) = 0;
        virtual int DACOM_API AddKey(float time, IDAComponent* child) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float outerTime, float innerTime) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        // *out receives a reference.
        virtual Genresult DACOM_API GetKeyValue(int index, IDAComponent** out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, IDAComponent* child) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;
    };

    // "FxRampSingleRamp", with IRampSingle children.
    struct IRampSingleRamp : INestedSingleRamp
    {
    };

    // "FxAnimatedSingleRamp", with IFxAnimatedSingle children.
    struct IAnimatedSingleRamp : INestedSingleRamp
    {
    };

    // "FxRampColorRamp", with IRampColor children.
    struct IRampColorRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampColorRamp* other) = 0;
        virtual int DACOM_API AddKey(float time, IRampColor* child) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual float* DACOM_API EvalRGB(float* out, float outerTime,
                                         float innerTime) = 0;
        virtual unsigned long DACOM_API EvalPacked(float outerTime, float innerTime) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        // *out receives a reference.
        virtual Genresult DACOM_API GetKeyValue(int index, IRampColor** out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, IRampColor* child) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;
    };

    // The loop type of an IFxAnimatedSingle: the low four bits apply before the first key, the high
    // four bits after the last one. Hold keeps the value of the end key, Repeat starts again,
    // RepeatOffset also adds the difference between last and first value each time, Oscillate runs
    // every second pass backwards, Linear continues with the slope of the end key.
    enum AnimatedSingleLoop : unsigned long
    {
        LOOP_HOLD = 0,
        LOOP_REPEAT = 1,
        LOOP_REPEAT_OFFSET = 2,
        LOOP_OSCILLATE = 3,
        LOOP_LINEAR = 4,
        LOOP_MODE_MASK = 0xF,
        LOOP_AFTER_SHIFT = 4
    };

    // One bit per channel, set while the channel has its identity value: translation x, y, z,
    // rotation x, y, z, scale x, y, z.
    enum AnimatedTransformChannel : unsigned long
    {
        CHANNEL_TRANSLATE_MASK = 0x7,
        CHANNEL_ROTATE_MASK = 0x38,
        CHANNEL_SCALE_MASK = 0x1C0,
        CHANNEL_ALL_IDENTITY = 0x1FF
    };

    // A curve ("1.11_IAnimatedSingle"). Without keys it has the value of its weight, 1.0 at first.
    // The key methods take and return three floats: value, slope before the key and slope after it.
    struct IFxAnimatedSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) = 0;
        virtual int DACOM_API GetKeyCount() const = 0;
        virtual Genresult DACOM_API SetWeight(float weight) = 0;
        virtual Genresult DACOM_API GetWeight(float* out) = 0;
        virtual int DACOM_API AddKey(float time, const float* value) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0;
        // AnimatedSingleLoop; the loop before the first key in the low four bits, after the last
        // key in the next four.
        virtual Genresult DACOM_API SetLoopType(unsigned long loopType) = 0;
        virtual Genresult DACOM_API GetLoopType(unsigned long* out) = 0;
        // mode is a RampMode. Also sets the loop type to LOOP_HOLD.
        virtual Genresult DACOM_API ComputeSlopes(unsigned long mode) const = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // Nine channels with a ramp each: translation x, y, z, rotation x, y, z in degrees, scale x, y,
    // z.
    struct IAnimatedTransform : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IAnimatedTransform* other) = 0;
        virtual Genresult DACOM_API GetChild(unsigned long index,
                                             IDAComponent** out) const = 0;
        virtual Genresult DACOM_API UpdateChannelFlags() = 0;
        virtual Genresult DACOM_API GetChannelFlags(unsigned long* out) = 0;
        virtual unsigned char DACOM_API IsIdentity() const = 0;
        virtual Genresult DACOM_API SetPackedModes(unsigned long highMode, unsigned long middleMode,
                                                   unsigned long lowMode) = 0;
        virtual Genresult DACOM_API GetPackedModes(unsigned long* highMode,
                                                   unsigned long* middleMode,
                                                   unsigned long* lowMode) = 0;
        virtual void DACOM_API Evaluate(float timeA, float timeB,
                                        Transform* out) = 0;
    };

    struct IFxEffect;

} // namespace AlchemyImpl
