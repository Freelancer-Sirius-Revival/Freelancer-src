// The public interfaces of thorn.dll, which plays THN scripts: motion path, parameter curve, script
// engine and the save and load parsers, with the entity and event descriptors they exchange. See
// docs/re/thorn.md and docs/re/thorn_thn_format.md.
//
// Retail: thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "Render/D3DLight8.h"

// A path through points. t runs from 0 at the start to 1 at the end.
struct IMotionPath : IDAComponent
{
    // A path without orientations is oriented along its tangent.
    virtual Genresult DACOM_API GetTransformAt(float t, Transform* outXform) = 0;
    virtual Genresult DACOM_API GetPositionAt(float t, Vector* outVec3) = 0;
    virtual Genresult DACOM_API GetOrientationAt(float t, Quaternion* outQuat) = 0;
    virtual Genresult DACOM_API GetTangentAt(float t, Vector* outVec3) = 0;
    // The arc length; -1 when the path has no points yet.
    virtual Genresult DACOM_API GetPathLength(float* outLength) = 0;
};


enum ThornEntityType
{
    THORN_ENTITY_COMPOUND = 1,
    THORN_ENTITY_DEFORMABLE = 2,
    THORN_ENTITY_CAMERA = 3,
    THORN_ENTITY_MONITOR = 4,
    THORN_ENTITY_LIGHT = 5,
    THORN_ENTITY_SOUND = 6,
    THORN_ENTITY_MARKER = 7,
    THORN_ENTITY_HARDPOINT = 8,
    THORN_ENTITY_SCENE = 9,
    THORN_ENTITY_SUB_SCENE = 10,
    THORN_ENTITY_MOTION_PATH = 11,
    THORN_ENTITY_DELETED = 12, // script keyword DELETED; never a live entity
    THORN_ENTITY_PSYS = 13,
};

// The part of an entity that an event refers to.
static const int THORN_TARGET_ROOT = 0;
static const int THORN_TARGET_HARDPOINT = 1;
static const int THORN_TARGET_PART = 2;

enum ThornEventType
{
    THORN_TYPE_USER_EVENT = 1,
    THORN_TYPE_SET_CAMERA = 2,
    THORN_TYPE_START_SOUND = 3,
    THORN_TYPE_LIGHT_PROP_ANIM = 4,
    THORN_TYPE_CAMERA_PROP_ANIM = 5,
    THORN_TYPE_PATH_ANIM = 6,
    THORN_TYPE_SPATIAL_PROP_ANIM = 7,
    THORN_TYPE_ATTACH_ENTITY = 8,
    THORN_TYPE_CONNECT_HARDPOINTS = 9,
    THORN_TYPE_START_MOTION = 10,
    THORN_TYPE_START_IK = 11,
    THORN_TYPE_START_SUB_SCENE = 12,
    THORN_TYPE_START_PSYS = 13,
    THORN_TYPE_PSYS_PROP_ANIM = 14,
    THORN_TYPE_AUDIO_PROP_ANIM = 15,
    THORN_TYPE_FOG_PROP_ANIM = 16,
    THORN_TYPE_REVERB_PROP_ANIM = 17,
    THORN_TYPE_FLOOR_HEIGHT_ANIM = 18,
    THORN_TYPE_SUBTITLE = 19,
};
static const int THORN_EVENT_TYPE_MIN = THORN_TYPE_USER_EVENT;
static const int THORN_EVENT_TYPE_MAX = THORN_TYPE_SUBTITLE;
// The keyword START: START_SOUND for a sound entity, START_MOTION for any other.
static const int THORN_TYPE_SCRIPT_START = 23;

// D3DLIGHTTYPE values; L_POINT, L_SPOT and L_DIRECT in a script.
enum ThornLightType
{
    THORN_LIGHT_POINT = 1,
    THORN_LIGHT_SPOT = 2,
    THORN_LIGHT_DIRECT = 3,
};

// Color holds integers from 0 to 255. ScriptCutoff is in degrees, D3d.Phi and D3d.Theta are in
// radians.
struct ThornLightProps
{
    int Color[3];
    Vector Direction;
    float ScriptRange;
    float ScriptCutoff;
    int On;
    int Infinite;
    // Position and Direction are not used. Phi holds the cutoff angle.
    D3DLight8 D3d;
};

// Reads and writes a motion path as text.
struct IPersistString : IDAComponent
{
    virtual Genresult DACOM_API Load(const char* text) = 0;
    // Leaves a closed path open (its text still says CLOSED).
    virtual Genresult DACOM_API Save(char* buffer, unsigned long size) = 0;
    virtual unsigned long DACOM_API EstimateSize() = 0;
};

struct ThornMotionPathDesc
{
    const char* PathType;
    IPersistString* MotionPath;
};

// The flags keywords of an entity. The meaning of the values 2, 4 and 8 depends on the entity type.
enum ThornEntityFlag
{
    THORN_ENTITY_FLAG_REFERENCE = 0x01,
    THORN_ENTITY_FLAG_HIDDEN = 0x10,
    THORN_ENTITY_FLAG_LIT_AMBIENT = 0x02,        // COMPOUND, DEFORMABLE and PSYS
    THORN_ENTITY_FLAG_LIT_DYNAMIC = 0x04,        // COMPOUND, DEFORMABLE and PSYS
    THORN_ENTITY_FLAG_SOUND_SPATIAL = 0x02,      // SOUND
    THORN_ENTITY_FLAG_SOUND_STREAM = 0x04,       // SOUND
    THORN_ENTITY_FLAG_SOUND_LOOP = 0x08,         // SOUND
    THORN_ENTITY_FLAG_FOG_PROPS_REMOVED = 0x20,   // SCENE
};

// The keywords X_AXIS to NEG_Z_AXIS. THORN_AXIS_UNSET is replaced when the entity is built.
enum ThornAxis
{
    THORN_AXIS_X = 0,
    THORN_AXIS_Y = 1,
    THORN_AXIS_Z = 2,
    THORN_AXIS_NEG_X = 3,
    THORN_AXIS_NEG_Y = 4,
    THORN_AXIS_NEG_Z = 5,
    THORN_AXIS_UNSET = 6,
};

// The descriptor tail of a CAMERA or MONITOR.
struct ThornCameraProps
{
    float Fovh;
    float NearPlane;
    float FarPlane;
    float Aspect;
};

enum ThornFogMode
{
    THORN_FOG_NONE = 0,
    THORN_FOG_EXP = 1,
    THORN_FOG_EXP2 = 2,
    THORN_FOG_LINEAR = 3,
};

// The fields of a scene's fog that an event or an entity sets.
enum ThornFogBit
{
    THORN_FOG_BIT_ON = 0x01,      // fogon
    THORN_FOG_BIT_TABLE = 0x02,   // fogtable
    THORN_FOG_BIT_COLOR = 0x04,   // fogcolor
    THORN_FOG_BIT_MODE = 0x08,    // fogmode
    THORN_FOG_BIT_START = 0x10,   // fogstart
    THORN_FOG_BIT_END = 0x20,     // fogend
    THORN_FOG_BIT_DENSITY = 0x40, // fogdensity
};

struct ThornFog8
{
    bool On;
    bool Table;
    int Color[3];
    unsigned int Mode;
    float Start;
    float End;
    float Density;
};

// The descriptor tail of a SCENE or SUB_SCENE.
struct ThornSceneProps
{
    int Ambient[3];          // RGB 0..255
    int DurationMs;
    int StartMs;
    unsigned int UpAxis;     // ThornAxis
    unsigned int FrontAxis;  // ThornAxis
    ThornFog8 Fog;
};

// Bit i selects the i-th field of ThornAudio8.
enum ThornAudioBit
{
    THORN_AUDIO_BIT_ATTENUATION = 0x01,
    THORN_AUDIO_BIT_PAN = 0x02,
    THORN_AUDIO_BIT_DMIN = 0x04,
    THORN_AUDIO_BIT_DMAX = 0x08,
    THORN_AUDIO_BIT_AIN = 0x10,
    THORN_AUDIO_BIT_AOUT = 0x20,
    THORN_AUDIO_BIT_ATOUT = 0x40,
    THORN_AUDIO_BIT_RMIX = 0x80,
};

// The cone angles Ain and Aout are in degrees.
struct ThornAudio8
{
    float Attenuation;
    float Pan;
    float Dmin;
    float Dmax;
    int Ain;
    int Aout;
    float Atout;
    float Rmix;
};

struct ThornEntitySnap
{
    int Type;             // THORN_ENTITY_*
    int Flags;
    Vector Pos;
    Matrix Orient;
    char* Name;
    char* TemplateName;   // the archetype nickname, or a name such as "PlayerShip"
    unsigned char LtGrp;
    unsigned char SrtGrp;
    unsigned char UsrFlg;
    union
    {
        ThornCameraProps Camera;
        float FloorHeight;
        ThornLightProps Light;
        ThornAudio8 Audio;
        float PsysSparam;
        ThornSceneProps Scene;
        ThornMotionPathDesc MotionPath;
    };
};

// A curve that maps a time from 0 to 1 to a value, defined by keys.
struct IParamCurve : IDAComponent
{
    virtual float DACOM_API Evaluate(float t) = 0;
    // The keys 0 and 1 are the ends. Their times are fixed and they cannot be deleted.
    virtual bool DACOM_API ReplaceKey(int id, float time, float value, float tangentIn,
                                      float tangentOut) = 0;
    virtual bool DACOM_API ReadKey(int id, float* outTime, float* outValue, float* outTangentIn,
                                   float* outTangentOut) = 0;
    virtual int DACOM_API AddKey(float time, float value, float tangentIn, float tangentOut) = 0;
    virtual bool DACOM_API DeleteKey(int id) = 0;
    virtual unsigned int DACOM_API GetKeyCount() const = 0;
    virtual int DACOM_API GetKeyID(int index) const = 0;
    virtual const char* DACOM_API GetClassID() const = 0;
    virtual const char* DACOM_API GetDisplayName() const = 0;
    // The time is the remainder of elapsed / period, as a fraction of the period.
    virtual float DACOM_API WrapEvaluate(int elapsed, int period) = 0;
    virtual void DACOM_API Rebuild() = 0;
    virtual ~IParamCurve() {}
};

// Bits of ThornEventDesc::Flags. The meaning of the value 2 depends on the event type.
static const int THORN_FLAG_SOUND_SPATIAL = 2;
static const int THORN_FLAG_SOUND_STREAM = 4;
static const int THORN_FLAG_SOUND_LOOP = 8;
static const int THORN_FLAG_MOTION_LOOP = 2;

// The common part of an event descriptor.
struct ThornEventDesc
{
    int Type;           // THORN_TYPE_*
    int StartMs;
    int Flags;
    int EventFlags;
    int UnusedZero;     // 0; nothing reads it
    int UniqueID;
    int DurationMs;
    int PrimaryIndex;
    int SecondaryIndex;
    IParamCurve* ParamCurve; // or null
    int ParamCurvePeriod;        // in ms; 0: the curve runs once over the duration
};

struct ThornPathEventDesc : ThornEventDesc
{
    float StartPercent;
    float StopPercent;
    float PercentDelta;
    Vector Offset;
    int LookAtUpAxis;
    int LookAtFrontAxis;
};

struct ThornCameraEventDesc : ThornEventDesc
{
    int Mask;
    float Target[4];
};

// The payload is passed on without a change. The loader sets it to 0 and passes the string
// user_event_string to IThornComContext instead.
struct ThornUserEventDesc : ThornEventDesc
{
    // Not owned when it is a pointer.
    unsigned int ExternalPayloadWord;
};

struct ThornAttachEventDesc : ThornEventDesc
{
    Vector Offset;
    int TargetType;
    int UpAxis;
    int FrontAxis;
    const char* TargetPart;
};

struct ThornSoundEventDesc : ThornEventDesc
{
    int SoundStartTime;
};

struct ThornSubSceneEventDesc : ThornEventDesc
{
    float StartTime;
};

struct ThornSubtitleEventDesc : ThornEventDesc
{
    unsigned int Strid;
};

struct ThornMotionEventDesc : ThornEventDesc
{
    float StartTime;
    float TransTime;
    float TimeScale;
    float Weight;
    char const* Animation;        // the animation script's name
    unsigned char UnusedMotionByte; // 0; nothing reads it
    float Heading;
    char const* LockedBone;
    float TransScale;
    int UnusedMotionInt;          // 0; nothing reads it
};

// The loader puts ik_id into Key; the event replaces it with its own address.
struct ThornStartIkDesc : ThornEventDesc
{
    void const* Key;              // identifies the IK to IIKControl
    int CountToRoot;
    int LookAtUpAxis;             // ThornAxis
    int LookAtFrontAxis;          // ThornAxis
    float Damping;
    bool PointAt;
    bool MoveTo;
    float TransitionDuration;
    char const* EndEffector;
    char const* TargetPart;
    int TargetType;               // THORN_TARGET_*
};

struct ThornConnectEventDesc : ThornEventDesc
{
    char const* Hardpoint;       // on the primary entity
    char const* ParentHardpoint;  // on the secondary entity
};

struct ThornSpatialEventDesc : ThornEventDesc
{
    int Mask;
    Matrix Orient;
    Vector Position;
    ::Quaternion Rotation;
    float AxisRotAngle;
    int AxisRotAxis;
    const char* TargetPart;
    int TargetType;
};

struct ThornLightEventDesc : ThornEventDesc
{
    int Mask;
    ThornLightProps Target;
};

// Bits of ThornReverbEventDesc::Mask.
enum ThornReverbBit
{
    THORN_REVERB_BIT_ENVIRONMENT = 0x1,
    THORN_REVERB_BIT_VOLUME = 0x2,
    THORN_REVERB_BIT_DECAY = 0x4,
    THORN_REVERB_BIT_DAMPING = 0x8,
};

struct ThornReverb4
{
    unsigned int Environment;
    float Volume;
    float Decay;
    float Damping;
};

struct ThornReverbEventDesc : ThornEventDesc
{
    int Mask;
    ThornReverb4 Target;
};

struct ThornAudioPropEventDesc : ThornEventDesc
{
    int Mask;
    ThornAudio8 Target;
};

enum ThornPsysBit
{
    THORN_PSYS_BIT_SPARAM = 0x1,
};

struct ThornPsysPropEventDesc : ThornEventDesc
{
    int Mask;
    float Sparam;
};

struct ThornFogEventDesc : ThornEventDesc
{
    int Mask;
    ThornFog8 Target;
};

struct ThornFloorEventDesc : ThornEventDesc
{
    float FloorHeight;
    const char* TargetPart;
    int TargetType;
};

// Receives the string of a user event when the script is loaded. The descriptor is the complete one
// of the event.
struct IThornComContext : IDAComponent
{
    virtual Genresult DACOM_API SetUserEventString(ThornUserEventDesc* descriptor, const char* string) = 0;
    virtual Genresult DACOM_API GetUserEventString(ThornUserEventDesc* descriptor, char* buffer, unsigned int size) = 0;
    virtual unsigned int DACOM_API GetUserEventStringLength(ThornUserEventDesc* descriptor) = 0;
};

// Borrowed by the script engine. Destroy is called only for the engine's own default parser. With
// freeMemory it deletes the object, otherwise it runs only the destructor.
struct IScriptEngine;
struct IFileSystem;
struct IThornLoadParser
{
    virtual void* DACOM_API Destroy(bool freeMemory) = 0;
    virtual unsigned int DACOM_API GetEntityCount() const = 0;
    virtual unsigned int DACOM_API GetEventCount() const = 0;
    virtual unsigned int DACOM_API GetDuration() const = 0;
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API Build(IFileSystem* fileSystem, IScriptEngine* engine,
                                      IThornComContext* comContext) = 0;
};

// Borrowed by the script engine.
struct IScriptEngine;
struct IFileSystem;
struct IThornSaveParser
{
    virtual void DACOM_API SetEntityCount(unsigned int count) = 0;
    virtual void DACOM_API SetEventCount(unsigned int count) = 0;
    virtual void DACOM_API SetDuration(unsigned int ms) = 0;
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem, IScriptEngine const* engine,
                                     IThornComContext* comContext) = 0;
};

enum ThornPlayState
{
    THORN_PLAYBACK_EMPTY = 0, // no entity added since the last clear
    THORN_PLAYBACK_LOADED = 2,
    THORN_PLAYBACK_RESET = 3, // stopped
    THORN_PLAYBACK_DONE = 4,  // the clock passed the end of a script that does not loop
    THORN_PLAYBACK_PAUSED = 5,
    THORN_PLAYBACK_PLAY = 6,
    THORN_PLAYBACK_LOOP = 7,
};

// Plays a THN script.
struct IScriptEngine : IDAComponent
{
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem) = 0;
    virtual unsigned long DACOM_API GetEntityCount() const = 0;
    // The index of an entity by its position in index order; -1 past the end.
    virtual int DACOM_API GetEntityHandle(int order) = 0;
    virtual ThornEntitySnap* DACOM_API GetEntityDescInOrder(int order) = 0;
    virtual ThornEntitySnap* DACOM_API GetEntityDesc(int index) = 0;
    virtual Genresult DACOM_API GetEntityPosition(int index, Vector* outVec3) = 0;
    virtual Genresult DACOM_API GetEntityOrientation(int index, Matrix* outMat9) = 0;
    virtual Genresult DACOM_API AttachEntity(int index, IDAComponent* engineObj) = 0;
    virtual Genresult DACOM_API DetachEntity(int index) = 0;
    virtual unsigned long DACOM_API GetEventCount() const = 0;
    virtual ThornEventDesc* DACOM_API GetEventByIndex(int index) = 0;
    virtual ThornEventDesc* DACOM_API GetEventByID(int id) = 0;
    virtual int DACOM_API GetScriptDuration() const = 0;
    virtual Genresult DACOM_API SetScriptDuration(int ms) = 0;
    virtual int DACOM_API GetClockMs() const = 0;
    virtual Genresult DACOM_API SetLooping(bool value) = 0;
    virtual ThornPlayState DACOM_API GetPlayState() const = 0;
    virtual Genresult DACOM_API StartPlayback(int dtMs) = 0;
    virtual Genresult DACOM_API StopPlayback() = 0;
    // A script that plays or loops becomes paused.
    virtual Genresult DACOM_API PausePlayback() = 0;
    virtual Genresult DACOM_API TickPlayback(int dtMs) = 0;
    virtual unsigned long DACOM_API GetUserPropCount(int index) const = 0;
    virtual const char* DACOM_API GetUserPropKey(int index, int n) const = 0;
    virtual Genresult DACOM_API GetUserProp(int index, const char* key, char** out) = 0;
    virtual Genresult DACOM_API SetUserProp(int index, const char* key,
                                            const char* value) = 0;
    virtual Genresult DACOM_API AddEntity(const ThornEntitySnap* desc, int* outIndex) = 0;
    virtual Genresult DACOM_API RemoveEntity(int index) = 0;
    virtual Genresult DACOM_API UpdateEntity(int index, const ThornEntitySnap* desc) = 0;
    virtual Genresult DACOM_API AddEvent(const ThornEventDesc* desc, int* outID) = 0;
    virtual Genresult DACOM_API RemoveEvent(int id) = 0;
    virtual Genresult DACOM_API SetComContext(IThornComContext* com) = 0;
    virtual Genresult DACOM_API SetLoadParser(IThornLoadParser* parser) = 0;
    virtual Genresult DACOM_API SetSaveParser(IThornSaveParser* parser) = 0;
    virtual Genresult DACOM_API LoadFromPath(const char* path) = 0;
    virtual Genresult DACOM_API SaveToPath(const char* path) = 0;
};
