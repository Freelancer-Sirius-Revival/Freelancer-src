// The binary interface of Thorn.dll and dacom.dll as the Thorn tests use it: the DACOM component
// manager, the file system, the script engine, the curve and path interfaces, the entity control
// interfaces, and the entity and event records.
//
// These are local copies of the layouts in src/include (DACOM/DACOM.h, ReadFile/ReadFile.h,
// Thorn/Thorn.h, Thorn/Controls.h) and src/Engine/Thorn/ThornInternal.h (ICRSpline). The tests
// do not include those headers, so that a rename of a member, a parameter or a type in src does
// not break the test build. Only the order of the virtual functions and the record layouts
// matter here, and those are the contract between Thorn.dll and its callers: if one of them
// changes, the test must change with it. abi_check.cpp compares the layouts below with the
// headers in src when the build can compile it.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>

namespace abi
{
    typedef long Genresult;

    static const Genresult GR_OK = 0;
    static const Genresult GR_GENERIC = -1;
    static const Genresult GR_INTERFACE_UNSUPPORTED = -3;

    struct Vector
    {
        float x, y, z;
    };

    // 3x3, row-major.
    struct Matrix
    {
        float e[3][3];
    };

    struct Transform
    {
        Matrix rotation;
        Vector translation;
    };

    struct Quaternion
    {
        float w, x, y, z;
    };

    struct D3DLight8
    {
        int Type;
        float Diffuse[4];
        float Specular[4];
        float Ambient[4];
        Vector Position;
        Vector Direction;
        float Range;
        float Falloff;
        float Attenuation[3];
        float Theta;
        float Phi;
    };
    static_assert(sizeof(D3DLight8) == 0x68, "D3DLight8");

    // ------------------------------------------------------------------------------------
    // DACOM
    // ------------------------------------------------------------------------------------

    struct IDAComponent
    {
        virtual Genresult __stdcall QueryInterface(const char* iid, void** out) = 0;
        virtual unsigned long __stdcall AddRef() = 0;
        virtual unsigned long __stdcall Release() = 0;
    };

    struct ComponentDesc
    {
        unsigned long Size;
        const char* InterfaceName;
    };

    struct AggregatedComponentDesc : ComponentDesc
    {
        IDAComponent* Outer;
        IDAComponent** InnerOut;
        const char* Value;
    };
    static_assert(sizeof(AggregatedComponentDesc) == 0x14, "AggregatedComponentDesc");

    struct ICOManager : IDAComponent
    {
        virtual Genresult __stdcall CreateInstance(ComponentDesc* desc, void** instance) = 0;
        virtual Genresult __stdcall RegisterComponent(IDAComponent* factory, const char* name,
                                                      void* priority) = 0;
        virtual Genresult __stdcall UnregisterComponent(IDAComponent* factory, const char* name) = 0;
        virtual Genresult __stdcall EnumerateComponents(const char* name, void* callback,
                                                        void* context) = 0;
        virtual Genresult __stdcall AddLibrary(const char* dllName) = 0;
        virtual Genresult __stdcall RemoveLibrary(const char* dllName) = 0;
        virtual Genresult __stdcall Shutdown() = 0;
        // Flag 2: iniPath holds the INI text itself.
        virtual Genresult __stdcall SetINIConfig(const char* iniPath, unsigned int flags) = 0;
    };

    struct IComponentFactory : IDAComponent
    {
        virtual Genresult __stdcall CreateInstance(ComponentDesc* desc, void** instance) = 0;
    };

    // The file system interface of ReadFile.dll. The tests implement it in memory.
    struct IFileSystem : IComponentFactory
    {
        virtual int __stdcall CloseFile(unsigned long handle) = 0;
        virtual int __stdcall Read(unsigned long handle, void* buffer, unsigned long size,
                                   unsigned long* bytesRead, unsigned long extra) = 0;
        virtual int __stdcall Write(unsigned long handle, const void* buffer, unsigned long size,
                                    unsigned long* bytesWritten, const void* positionOverride) = 0;
        virtual int __stdcall GetOverlappedResult(unsigned long, unsigned long, unsigned long,
                                                  unsigned long) = 0;
        virtual int __stdcall SeekFile(unsigned long handle, unsigned long offLow,
                                       unsigned long* offHighOut, unsigned long origin) = 0;
        virtual int __stdcall SetEndOfFile(unsigned long handle) = 0;
        virtual unsigned long __stdcall GetSize(unsigned long handle, unsigned long* highOut) = 0;
        virtual int __stdcall LockFileRegion(unsigned long, unsigned long, unsigned long,
                                             unsigned long, unsigned long) = 0;
        virtual int __stdcall UnlockFileRegion(unsigned long, unsigned long, unsigned long,
                                               unsigned long, unsigned long) = 0;
        virtual int __stdcall GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) = 0;
        virtual int __stdcall SetFileTimes(unsigned long, unsigned long, unsigned long,
                                           unsigned long) = 0;
        virtual int __stdcall CreateMapping(unsigned long, unsigned long, unsigned long,
                                            unsigned long, unsigned long, unsigned long) = 0;
        virtual int __stdcall MapFileView(unsigned long, unsigned long, unsigned long,
                                          unsigned long, unsigned long) = 0;
        virtual int __stdcall UnmapFileView(unsigned long) = 0;
        virtual int __stdcall FindFirst(const char*, WIN32_FIND_DATAA*) = 0;
        virtual int __stdcall FindNext(unsigned long, WIN32_FIND_DATAA*) = 0;
        virtual int __stdcall FindClose(unsigned long) = 0;
        virtual int __stdcall CreateNode(const char*, unsigned long) = 0;
        virtual int __stdcall RemoveNode(unsigned long) = 0;
        virtual int __stdcall GetCurrentPath(unsigned long, char*) = 0;
        virtual int __stdcall OpenNode(const char*) = 0;
        virtual int __stdcall RemoveFile(unsigned long) = 0;
        virtual int __stdcall CopyFileTo(unsigned long, unsigned long, unsigned long) = 0;
        virtual int __stdcall MoveFileTo(unsigned long, unsigned long) = 0;
        virtual int __stdcall GetPathAttributes(const char*) = 0;
        virtual int __stdcall SetPathAttributes(unsigned long, unsigned long) = 0;
        virtual int __stdcall GetFileSystemError() = 0;
        virtual int __stdcall OpenByDesc(void* desc) = 0;
        virtual int __stdcall GetFilePosition(unsigned long, unsigned long*) = 0;
        virtual void __stdcall GetFileSysPath(char* out, unsigned long maxChars) = 0;
        virtual int __stdcall GetAccessFlags() = 0;
        virtual int __stdcall GetParentFileSystem(IFileSystem** out) = 0;
        virtual int __stdcall FailOperation90(unsigned long, unsigned long) = 0;
        virtual int __stdcall FailOperation94(unsigned long, unsigned long) = 0;
        virtual int __stdcall FailOperation98(unsigned long, unsigned long, unsigned long,
                                              unsigned long, unsigned long) = 0;
        virtual int __stdcall FailOperation9C(unsigned long, unsigned long, unsigned long,
                                              unsigned long, unsigned long) = 0;
        virtual int __stdcall InvokeLockedCallback(unsigned long, unsigned long,
                                                   unsigned long) = 0;
        virtual int __stdcall ResolvePath(char*, const char*, unsigned long) = 0;
    };

    // ------------------------------------------------------------------------------------
    // Thorn records
    // ------------------------------------------------------------------------------------

    enum EntityType
    {
        ENTITY_COMPOUND = 1,
        ENTITY_DEFORMABLE = 2,
        ENTITY_CAMERA = 3,
        ENTITY_MONITOR = 4,
        ENTITY_LIGHT = 5,
        ENTITY_SOUND = 6,
        ENTITY_MARKER = 7,
        ENTITY_HARDPOINT = 8,
        ENTITY_SCENE = 9,
        ENTITY_SUB_SCENE = 10,
        ENTITY_MOTION_PATH = 11,
        ENTITY_DELETED = 12,
        ENTITY_PSYS = 13,
    };

    enum EventType
    {
        EVENT_USER = 1,
        EVENT_SET_CAMERA = 2,
        EVENT_START_SOUND = 3,
        EVENT_LIGHT_PROP_ANIM = 4,
        EVENT_CAMERA_PROP_ANIM = 5,
        EVENT_PATH_ANIM = 6,
        EVENT_SPATIAL_PROP_ANIM = 7,
        EVENT_ATTACH_ENTITY = 8,
        EVENT_CONNECT_HARDPOINTS = 9,
        EVENT_START_MOTION = 10,
        EVENT_START_IK = 11,
        EVENT_START_SUB_SCENE = 12,
        EVENT_START_PSYS = 13,
        EVENT_PSYS_PROP_ANIM = 14,
        EVENT_AUDIO_PROP_ANIM = 15,
        EVENT_FOG_PROP_ANIM = 16,
        EVENT_REVERB_PROP_ANIM = 17,
        EVENT_FLOOR_HEIGHT_ANIM = 18,
        EVENT_SUBTITLE = 19,
    };

    struct LightProps
    {
        int Color[3];
        Vector Direction;
        float ScriptRange;
        float ScriptCutoff;
        int On;
        int Infinite;
        D3DLight8 D3d;
    };
    static_assert(sizeof(LightProps) == 0x90, "LightProps");

    struct IPersistString;

    struct MotionPathDesc
    {
        const char* PathType;
        IPersistString* MotionPath;
    };

    struct CameraProps
    {
        float Fovh;
        float NearPlane;
        float FarPlane;
        float Aspect;
    };

    struct EntitySnap
    {
        int Type;
        int Flags;
        Vector Pos;
        Matrix Orient;
        char* Name;
        char* TemplateName;
        unsigned char LtGrp;
        unsigned char SrtGrp;
        unsigned char UsrFlg;
        union
        {
            CameraProps Camera;
            float FloorHeight;
            LightProps Light;
            float Audio[8];      // ain and aout (slots 4 and 5) hold integer bits
            float PsysSparam;
            unsigned int SceneWords[15];
            MotionPathDesc MotionPath;
            unsigned int Words[36];
        };
    };
    static_assert(offsetof(EntitySnap, Camera) == 68, "EntitySnap tail");
    static_assert(sizeof(EntitySnap) == 68 + 144, "EntitySnap");

    // The scene words of a SCENE / SUB_SCENE entity.
    enum SceneWord
    {
        SCENE_DURATION = 3,
        SCENE_START = 4,
        SCENE_UP = 5,
        SCENE_FRONT = 6,
        SCENE_FOG = 7,
    };

    struct IParamCurve;

    struct EventDesc
    {
        int Type;
        int StartMs;
        int Flags;
        int EventFlags;
        int Field10;
        int UniqueID;
        int DurationMs;
        int PrimaryIndex;
        int SecondaryIndex;
        IParamCurve* ParamCurve;
        int ParamCurvePeriod;
    };
    static_assert(sizeof(EventDesc) == 44, "EventDesc");

    struct PathEventDesc : EventDesc
    {
        float StartPercent;
        float StopPercent;
        float PercentDelta;
        Vector Offset;
        int LookAtUpAxis;
        int LookAtFrontAxis;
    };

    struct CameraEventDesc : EventDesc
    {
        int Mask;
        float Target[4];
    };

    struct UserEventDesc : EventDesc
    {
        unsigned int ExternalPayloadWord;
    };

    struct AttachEventDesc : EventDesc
    {
        Vector Offset;
        int TargetType;
        int UpAxis;
        int FrontAxis;
        const char* TargetPart;
    };

    struct SoundEventDesc : EventDesc
    {
        int SoundStartTime;
    };

    struct SubSceneEventDesc : EventDesc
    {
        float StartTime;
    };

    struct SubtitleEventDesc : EventDesc
    {
        unsigned int Strid;
    };

    struct MotionEventDesc : EventDesc
    {
        float StartTime;
        float TransTime;
        float TimeScale;
        float Weight;
        const char* Animation;
        unsigned char Field40;
        float Heading;
        const char* LockedBone;
        float TransScale;
        int Field50;
    };

    struct IkEventDesc : EventDesc
    {
        const void* Key;
        int CountToRoot;
        int LookAtUpAxis;
        int LookAtFrontAxis;
        float Damping;
        unsigned char PointAt;
        unsigned char MoveTo;
        float TransitionDuration;
        const char* EndEffector;
        const char* TargetPart;
        int TargetType;
    };

    struct ConnectEventDesc : EventDesc
    {
        const char* Hardpoint;
        const char* ParentHardpoint;
    };

    struct Fog8
    {
        unsigned char On;
        unsigned char Table;
        unsigned char Pad[2];
        int Color[3];
        unsigned int Mode;
        float Start;
        float End;
        float Density;
    };
    static_assert(sizeof(Fog8) == 32, "Fog8");

    struct SpatialEventDesc : EventDesc
    {
        int Mask;
        Matrix Orient;
        Vector Position;
        Quaternion Rotation;
        float AxisRotAngle;
        int AxisRotAxis;
        const char* TargetPart;
        int TargetType;
    };

    struct LightEventDesc : EventDesc
    {
        int Mask;
        LightProps Target;
    };

    struct Reverb4
    {
        unsigned int Environment;
        float Volume;
        float Decay;
        float Damping;
    };

    struct ReverbEventDesc : EventDesc
    {
        int Mask;
        Reverb4 Target;
    };

    struct Audio8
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

    struct AudioPropEventDesc : EventDesc
    {
        int Mask;
        Audio8 Target;
    };

    struct PsysPropEventDesc : EventDesc
    {
        int Mask;
        float Sparam;
    };

    struct FogEventDesc : EventDesc
    {
        int Mask;
        Fog8 Target;
    };

    struct FloorEventDesc : EventDesc
    {
        float FloorHeight;
        const char* TargetPart;
        int TargetType;
    };

    // ------------------------------------------------------------------------------------
    // Thorn interfaces
    // ------------------------------------------------------------------------------------

    struct IMotionPath : IDAComponent
    {
        virtual Genresult __stdcall GetTransformAt(float t, Transform* out) = 0;
        virtual Genresult __stdcall GetPositionAt(float t, Vector* out) = 0;
        virtual Genresult __stdcall GetOrientationAt(float t, Quaternion* out) = 0;
        virtual Genresult __stdcall GetTangentAt(float t, Vector* out) = 0;
        virtual Genresult __stdcall GetPathLength(float* outLength) = 0;
    };

    struct IPersistString : IDAComponent
    {
        virtual Genresult __stdcall Load(const char* text) = 0;
        virtual Genresult __stdcall Save(char* buffer, unsigned long size) = 0;
        virtual unsigned long __stdcall EstimateSize() = 0;
    };

    // Only the first slots; the slots after Rebuild are not called by the tests.
    struct IParamCurve : IDAComponent
    {
        virtual float __stdcall Evaluate(float t) = 0;
        virtual unsigned char __stdcall ReplaceKey(int id, float time, float value,
                                                   float tangentIn, float tangentOut) = 0;
        virtual unsigned char __stdcall ReadKey(int id, float* outTime, float* outValue,
                                                float* outTangentIn, float* outTangentOut) = 0;
        virtual int __stdcall AddKey(float time, float value, float tangentIn,
                                     float tangentOut) = 0;
        virtual unsigned char __stdcall DeleteKey(int id) = 0;
        virtual unsigned int __stdcall GetKeyCount() = 0;
        virtual int __stdcall GetKeyID(int index) = 0;
        virtual const char* __stdcall GetClassID() = 0;
        virtual const char* __stdcall GetDisplayName() = 0;
        virtual float __stdcall WrapEvaluate(int elapsed, int period) = 0;
        virtual void __stdcall Rebuild() = 0;
    };

    // The Catmull-Rom spline facet of the path components (ThornInternal.h).
    struct ICRSpline : IDAComponent
    {
        virtual Genresult __stdcall SetPoint(unsigned int index, float* point) = 0;
        virtual Genresult __stdcall LoadPoints(const float* points, unsigned long count) = 0;
        virtual unsigned long __stdcall GetPointCount() = 0;
        virtual Genresult __stdcall GetPoint(unsigned int index, float* outPoint) = 0;
        virtual Genresult __stdcall GetPointTime(unsigned int index, float* outValue) = 0;
        virtual Genresult __stdcall SetClosed(unsigned char closed) = 0;
        virtual Genresult __stdcall IsClosed() = 0;
        virtual Genresult __stdcall SetOrientation(unsigned int index, float* orientation) = 0;
        virtual Genresult __stdcall SetOrientations(unsigned int count, float* orientations) = 0;
        virtual Genresult __stdcall GetOrientation(unsigned int index, float* outOrientation) = 0;
        virtual Genresult __stdcall SetTransform(unsigned int index, const float* records) = 0;
        virtual Genresult __stdcall SetTransforms(unsigned int count, const Transform* records) = 0;
        virtual Genresult __stdcall GetTransform(unsigned int index, float* outTransform) = 0;
    };

    struct IThornComContext : IDAComponent
    {
        virtual Genresult __stdcall SetUserEventString(UserEventDesc* desc, const char* text) = 0;
        virtual Genresult __stdcall GetUserEventString(UserEventDesc* desc, char* buffer,
                                                       unsigned int size) = 0;
        virtual unsigned int __stdcall GetUserEventStringLength(UserEventDesc* desc) = 0;
    };

    // The script engine. Entity handles and records travel as 32-bit words; the slot types of
    // the published header (void* or int) do not change the calling convention.
    struct IScriptEngine : IDAComponent
    {
        virtual Genresult __stdcall Slot3(void* a, void* b) = 0;
        virtual Genresult __stdcall Load(IFileSystem* fileSystem) = 0;
        virtual Genresult __stdcall Save(IFileSystem* fileSystem) = 0;
        virtual unsigned long __stdcall GetEntityCount() = 0;
        virtual INT_PTR __stdcall GetEntityHandle(int order) = 0;
        virtual EntitySnap* __stdcall GetEntityDescInOrder(int order) = 0;
        virtual EntitySnap* __stdcall GetEntityDesc(int index) = 0;
        virtual Genresult __stdcall GetEntityPosition(int index, Vector* out) = 0;
        virtual Genresult __stdcall GetEntityOrientation(int index, Matrix* out) = 0;
        virtual Genresult __stdcall AttachEntity(int index, IDAComponent* object) = 0;
        virtual Genresult __stdcall DetachEntity(int index) = 0;
        virtual unsigned long __stdcall GetEventCount() = 0;
        virtual EventDesc* __stdcall GetEventByIndex(int index) = 0;
        virtual EventDesc* __stdcall GetEventByID(int id) = 0;
        virtual int __stdcall GetScriptDuration() = 0;
        virtual Genresult __stdcall SetScriptDuration(int ms) = 0;
        virtual int __stdcall GetClockMs() = 0;
        // A member call (__thiscall), not __stdcall.
        virtual Genresult __thiscall SetLooping(unsigned char value) = 0;
        virtual Genresult __stdcall GetPlayState() = 0;
        virtual Genresult __stdcall StartPlayback(int arg) = 0;
        virtual Genresult __stdcall StopPlayback() = 0;
        virtual Genresult __stdcall PausePlayback() = 0;
        virtual Genresult __stdcall Slot25Start(int arg) = 0;
        virtual Genresult __stdcall TickPlayback(int dtMs) = 0;
        virtual Genresult __stdcall Slot27(void* a) = 0;
        virtual Genresult __stdcall Slot28(void* a, void* b) = 0;
        virtual Genresult __stdcall Slot29(void* a, void* b, void* c) = 0;
        virtual Genresult __stdcall Slot30(void* a, void* b, void* c) = 0;
        virtual unsigned long __stdcall GetUserPropCount(int index) = 0;
        virtual const char* __stdcall GetUserPropKey(int index, int n) = 0;
        virtual Genresult __stdcall GetUserProp(INT_PTR index, const char* key, char** out) = 0;
        virtual Genresult __stdcall SetUserProp(int index, const char* key, const char* value) = 0;
        virtual Genresult __stdcall AddEntity(EntitySnap* desc, int* outIndex) = 0;
        virtual Genresult __stdcall RemoveEntity(int index) = 0;
        virtual Genresult __stdcall UpdateEntity(int index, EntitySnap* desc) = 0;
        virtual Genresult __stdcall AddEvent(const EventDesc* desc, int* outID) = 0;
        virtual Genresult __stdcall RemoveEvent(int id) = 0;
        virtual Genresult __stdcall SetComContext(IThornComContext* com) = 0;
        virtual Genresult __stdcall SetLoadParser(void* parser) = 0;
        virtual Genresult __stdcall SetSaveParser(void* parser) = 0;
        virtual Genresult __stdcall LoadFromPath(const char* path) = 0;
        virtual Genresult __stdcall SaveToPath(const char* path) = 0;
    };

    // ------------------------------------------------------------------------------------
    // The entity control interfaces (Controls.h). The tests implement them as stubs.
    // ------------------------------------------------------------------------------------

    struct IGeoTransformControl : IDAComponent
    {
        virtual Genresult __stdcall SetPosition(const Vector* position) = 0;
        virtual Genresult __stdcall SetOrientation(const Matrix* orient) = 0;
        virtual Genresult __stdcall GetPosition(Vector* out) = 0;
        virtual Genresult __stdcall GetOrientation(Matrix* out) = 0;
    };

    struct ICameraControl : IDAComponent
    {
        virtual Genresult __stdcall SetFov(const float* fov) = 0;
        virtual Genresult __stdcall CameraSlot4(void* arg) = 0;
        virtual Genresult __stdcall SetAspect(const float* aspect) = 0;
        virtual Genresult __stdcall SetNear(const float* value) = 0;
        virtual Genresult __stdcall SetFar(const float* value) = 0;
        virtual Genresult __stdcall GetFov(float* out) = 0;
        virtual Genresult __stdcall CameraSlot9(void* arg) = 0;
        virtual Genresult __stdcall GetAspect(float* out) = 0;
        virtual Genresult __stdcall GetNear(float* out) = 0;
        virtual Genresult __stdcall GetFar(float* out) = 0;
    };

    struct IScriptControl : IDAComponent
    {
        virtual Genresult __stdcall Start(int arg) = 0;
        virtual Genresult __stdcall Tick(int dtMs) = 0;
        virtual Genresult __stdcall Stop() = 0;
        virtual int __stdcall GetDuration() = 0;
    };

    struct ICompoundControl : IDAComponent
    {
        virtual Genresult __stdcall StartMotion(void* desc) = 0;
        virtual Genresult __stdcall StopMotion(void* desc) = 0;
        virtual Genresult __stdcall SetFloorHeight(float height) = 0;
        virtual Genresult __stdcall AdvanceTime(int deltaMs) = 0;
        virtual Genresult __stdcall ConnectHardpoints(void* desc) = 0;
        virtual Genresult __stdcall DisconnectHardpoints(void* desc) = 0;
        virtual Genresult __stdcall GetHardpointXform(int targetType, const char* name,
                                                      Transform* out) = 0;
        virtual Genresult __stdcall GetFloorHeight(float* out) = 0;
        virtual Genresult __stdcall SetTransform(const Transform* transform) = 0;
        virtual Genresult __stdcall GetTransform(Transform* out) = 0;
    };

    struct IIKControl : IDAComponent
    {
        virtual Genresult __stdcall StartIk(void* desc, Vector* position, Matrix* orient) = 0;
        virtual Genresult __stdcall StopIk(void* desc) = 0;
        virtual Genresult __stdcall UpdateIk(void* desc, Vector* position, Matrix* orient) = 0;
    };

    struct ILightControl : IDAComponent
    {
        virtual Genresult __stdcall SetColor(int* rgb) = 0;
        virtual Genresult __stdcall SetDirection(Vector* dir) = 0;
        virtual Genresult __stdcall SetRange(float range) = 0;
        virtual Genresult __stdcall SetCutoff(float radians) = 0;
        virtual Genresult __stdcall SetOn(int on) = 0;
        virtual Genresult __stdcall SetInfinite(int isInfinite) = 0;
        virtual Genresult __stdcall GetColor(int* outRGB) = 0;
        virtual Genresult __stdcall GetDirection(Vector* outDir) = 0;
        virtual Genresult __stdcall GetRange(float* outRange) = 0;
        virtual Genresult __stdcall GetCutoff(float* outRadians) = 0;
        virtual Genresult __stdcall GetOn(int* outOn) = 0;
        virtual Genresult __stdcall GetInfinite(int* outIsInfinite) = 0;
        virtual Genresult __stdcall Slot15() = 0;
        virtual Genresult __stdcall Slot16(void*) = 0;
        virtual Genresult __stdcall Slot17(void*) = 0;
        virtual Genresult __stdcall Slot18(void*) = 0;
        virtual Genresult __stdcall Slot19(void*) = 0;
    };

    struct ID3DLightControl : IDAComponent
    {
        virtual Genresult __stdcall SetOn(int on) = 0;
        virtual Genresult __stdcall SetLight(const void* light) = 0;
        virtual Genresult __stdcall SetDirection(Vector* dir) = 0;
        virtual Genresult __stdcall GetOn(int* outOn) = 0;
        virtual Genresult __stdcall GetLight(void* outLight) = 0;
        virtual Genresult __stdcall GetDirection(Vector* outDir) = 0;
    };

    struct IFogControl : IDAComponent
    {
        virtual Genresult __stdcall SetOn(unsigned char on) = 0;
        virtual Genresult __stdcall GetOn(unsigned char* outOn) = 0;
        virtual Genresult __stdcall SetColor(const int* rgb) = 0;
        virtual Genresult __stdcall GetColor(int* outRGB) = 0;
        virtual Genresult __stdcall SetRange(float start, float end, float density) = 0;
        virtual Genresult __stdcall GetRange(float* start, float* end, float* density) = 0;
        virtual Genresult __stdcall SetTableMode(unsigned char table, unsigned int mode) = 0;
        virtual Genresult __stdcall GetTableMode(unsigned char* table, unsigned int* mode) = 0;
        virtual Genresult __stdcall SetPacked(const Fog8* packed) = 0;
        virtual Genresult __stdcall GetPacked(Fog8* out) = 0;
        virtual Genresult __stdcall SetRangeValue(const float* start, const float* end,
                                                  const float* density) = 0;
    };

    struct IReverbControl : IDAComponent
    {
        virtual Genresult __stdcall SetReverb(unsigned int environment, float volume, float decay,
                                              float damping) = 0;
        virtual Genresult __stdcall GetReverb(unsigned int* environment, float* volume,
                                              float* decay, float* damping) = 0;
    };

    struct IPSysControl : IDAComponent
    {
        virtual Genresult __stdcall Start() = 0;
        virtual Genresult __stdcall StopEffect() = 0;
        virtual Genresult __stdcall Tick(int deltaMs) = 0;
        virtual Genresult __stdcall SetSparam(float value) = 0;
        virtual Genresult __stdcall GetSparam(float* out) = 0;
    };

    struct ISoundControl : IDAComponent
    {
        virtual Genresult __stdcall StartSound(void* desc, int timeMs) = 0;
        virtual Genresult __stdcall StopSound(void* desc) = 0;
        virtual Genresult __stdcall SetAttenuation(float value) = 0;
        virtual Genresult __stdcall SetPan(float value) = 0;
        virtual Genresult __stdcall GetAttenuation(float* out) = 0;
        virtual Genresult __stdcall GetPan(float* out) = 0;
        virtual Genresult __stdcall SetAudioProps(const float* props8, int mask) = 0;
        virtual Genresult __stdcall GetAudioProps(float* props8, int mask) = 0;
    };

    struct ISubtitleControl : IDAComponent
    {
        virtual Genresult __stdcall ShowSubtitle(int stringID) = 0;
        virtual Genresult __stdcall HideSubtitle(int stringID) = 0;
        virtual Genresult __stdcall Slot5() = 0;
        virtual Genresult __stdcall Slot6() = 0;
        virtual Genresult __stdcall Slot7(void*) = 0;
        virtual Genresult __stdcall Slot8(void*) = 0;
        virtual Genresult __stdcall Slot9(void*) = 0;
        virtual Genresult __stdcall Slot10(void*) = 0;
        virtual Genresult __stdcall Slot11(void*) = 0;
        virtual Genresult __stdcall Slot12(void*) = 0;
        virtual Genresult __stdcall Slot13(void*) = 0;
        virtual Genresult __stdcall Slot14(void*) = 0;
        virtual Genresult __stdcall Slot15(void*) = 0;
    };

    struct IUserEventControl : IDAComponent
    {
        virtual Genresult __stdcall StartUserEvent(void* desc) = 0;
        virtual Genresult __stdcall StopUserEvent(void* desc) = 0;
        virtual Genresult __stdcall Slot5() = 0;
        virtual Genresult __stdcall Slot6() = 0;
        virtual Genresult __stdcall Slot7(void*) = 0;
        virtual Genresult __stdcall Slot8(void*) = 0;
        virtual Genresult __stdcall Slot9(void*) = 0;
        virtual Genresult __stdcall Slot10(void*) = 0;
        virtual Genresult __stdcall Slot11(void*) = 0;
        virtual Genresult __stdcall Slot12(void*) = 0;
        virtual Genresult __stdcall Slot13(void*) = 0;
        virtual Genresult __stdcall Slot14(void*) = 0;
        virtual Genresult __stdcall Slot15(void*) = 0;
    };

    // Interface names (DACOM/IIDs.h).
    static const char IID_IScriptEngine[] = "1.11_IScriptEngine";
    static const char IID_IGeoTransformControl[] = "1.11_IGeoTransformControl";
    static const char IID_ICameraControl[] = "1.11_ICameraControl";
    static const char IID_IScriptControl[] = "1.11_IScriptControl";
    static const char IID_ICompoundControl[] = "1.11_ICompoundControl";
    static const char IID_IIKControl[] = "1.11_IIKControl";
    static const char IID_ILightControl[] = "1.11_ILightControl";
    static const char IID_ID3DLightControl[] = "1.11_ID3DLightControl";
    static const char IID_IFogControl[] = "1.11_IFogControl";
    static const char IID_IReverbControl[] = "1.11_IReverbControl";
    static const char IID_IPSysControl[] = "1.11_IPSysControl";
    static const char IID_ISoundControl[] = "1.11_ISoundControl";
    static const char IID_ISubtitleControl[] = "1.11_ISubtitleControl";
    static const char IID_IUserEventControl[] = "1.11_IUserEventControl";
    static const char IID_IMotionPath[] = "1.11_IMotionPath";
    static const char IID_IParamCurve[] = "1.11_IParamCurve";
    static const char IID_IPersistString[] = "1.11_IPersistString";
    static const char IID_ICRSpline[] = "1.11_ICRSpline";
    static const char IID_IFileSystem[] = "1.11_IFileSystem";
} // namespace abi
