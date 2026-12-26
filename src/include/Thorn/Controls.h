// The Thorn entity control interfaces: small DACOM facets that thorn.dll queries from the object a
// script entity is attached to (transform, camera, script, compound, IK, light).
//
// CThornComponent and its subclasses in src/Freelancer/Client/GameFlow/Thorn implement them.
// CThornComponent answers GR_INTERFACE_UNSUPPORTED for ILightControl, IScriptControl,
// ISubtitleControl and IUserEventControl.
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

struct D3DLight8;
struct ThornMotionEventDesc;
struct ThornConnectEventDesc;
struct ThornStartIkDesc;
struct ThornSoundEventDesc;
struct ThornUserEventDesc;

// a Thorn object answers E_NOINTERFACE (-3) for them.

// Position and orientation of the entity. Every entity type has it.
struct IGeoTransformControl : IDAComponent
{
    virtual Genresult DACOM_API SetPosition(const Vector* position) = 0;
    virtual Genresult DACOM_API SetOrientation(const Matrix* orient9) = 0;
    virtual Genresult DACOM_API GetPosition(Vector* outPosition) = 0;
    virtual Genresult DACOM_API GetOrientation(Matrix* outOrient9) = 0;
};

// Camera and monitor entities. The client does not implement SetAspect and GetAspect.
struct ICameraControl : IDAComponent
{
    virtual Genresult DACOM_API SetFov(const float* fov) = 0;
    virtual Genresult DACOM_API SetAspect(const float* aspect) = 0;
    virtual Genresult DACOM_API SetNear(const float* nearObject) = 0;
    virtual Genresult DACOM_API SetFar(const float* farObject) = 0;
    virtual Genresult DACOM_API GetFov(float* outFov) = 0;
    virtual Genresult DACOM_API GetAspect(float* outAspect) const = 0;
    virtual Genresult DACOM_API GetNear(float* outNear) = 0;
    virtual Genresult DACOM_API GetFar(float* outFar) = 0;
};

// A sub-scene entity. The parent scene plays the sub-scene through it; the script engine of the
// sub-scene implements it.
struct IScriptControl : IDAComponent
{
    virtual Genresult DACOM_API Start(int dtMs) = 0;
    virtual Genresult DACOM_API Tick(int dtMs) = 0;
    virtual Genresult DACOM_API Stop() = 0;
    virtual int DACOM_API GetDuration() const = 0;
};

// Compound and deformable entities: motions, hardpoints and floor height.
struct ICompoundControl : IDAComponent
{
    virtual Genresult DACOM_API StartMotion(const ThornMotionEventDesc* desc) = 0;
    virtual Genresult DACOM_API StopMotion(const ThornMotionEventDesc* desc) = 0;
    virtual Genresult DACOM_API SetFloorHeight(float height) = 0;
    virtual Genresult DACOM_API AdvanceTime(int deltaMs) = 0;
    virtual Genresult DACOM_API ConnectHardpoints(const ThornConnectEventDesc* desc) = 0;
    virtual Genresult DACOM_API DisconnectHardpoints(const ThornConnectEventDesc* desc) = 0;
    // targetType is THORN_TARGET_*: the root, a named hardpoint or a named part.
    virtual Genresult DACOM_API GetHardpointXform(int targetType, const char* name,
                                                  Transform* outXform) = 0;
    virtual Genresult DACOM_API GetFloorHeight(float* outHeight) = 0;
    virtual Genresult DACOM_API SetTransform(const Transform* transform12) = 0;
    virtual Genresult DACOM_API GetTransform(Transform* outTransform12) = 0;
};

// Inverse kinematics of deformable entities.
struct IIKControl : IDAComponent
{
    // StartIk begins an aim, UpdateIk moves its target and StopIk ends it. The Key of the
    // descriptor identifies the aim.
    virtual Genresult DACOM_API StartIk(const ThornStartIkDesc* desc, const Vector* position,
                                        const Matrix* orientation) = 0;
    virtual Genresult DACOM_API StopIk(const ThornStartIkDesc* desc) = 0;
    virtual Genresult DACOM_API UpdateIk(const ThornStartIkDesc* desc, Vector* position,
                                         Matrix* orientation) = 0;
};

// Light and scene entities. No module implements ILightControl, ISubtitleControl or
// IUserEventControl, so these controls are always null.
struct ILightControl : IDAComponent
{
    virtual Genresult DACOM_API SetColor(int* rgb) = 0;
    virtual Genresult DACOM_API SetDirection(Vector* dir) = 0;
    virtual Genresult DACOM_API SetRange(float range) = 0;
    virtual Genresult DACOM_API SetCutoff(float radians) = 0;
    virtual Genresult DACOM_API SetOn(int on) = 0;
    // 1 for a directional light.
    virtual Genresult DACOM_API SetInfinite(int isInfinite) = 0;
    virtual Genresult DACOM_API GetColor(int* outRGB) = 0;
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0;
    virtual Genresult DACOM_API GetRange(float* outRange) = 0;
    virtual Genresult DACOM_API GetCutoff(float* outRadians) = 0;
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;
    virtual Genresult DACOM_API GetInfinite(int* outIsInfinite) = 0;
};

// The Direct3D properties of a light entity.
struct ID3DLightControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(int on) = 0;
    virtual Genresult DACOM_API SetLight(const D3DLight8* d3DLight8) = 0;
    virtual Genresult DACOM_API SetDirection(const Vector* dir) = 0;
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;
    virtual Genresult DACOM_API GetLight(D3DLight8* outD3DLight8) = 0;
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0;
};

// Scene entities. SetPacked and GetPacked exchange the whole fog record.
struct ThornFog8;
struct IFogControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(bool on) = 0;
    virtual Genresult DACOM_API GetOn(bool* outOn) = 0;
    virtual Genresult DACOM_API SetColor(const int* rgb3) = 0;
    virtual Genresult DACOM_API GetColor(int* outRGB3) = 0;
    virtual Genresult DACOM_API SetRange(float start, float end, float density) = 0;
    virtual Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                         float* outDensity) = 0;
    virtual Genresult DACOM_API SetTableMode(bool table, unsigned int mode) = 0;
    virtual Genresult DACOM_API GetTableMode(bool* outTable,
                                             unsigned int* outMode) = 0;
    virtual Genresult DACOM_API SetPacked(const ThornFog8* packed) = 0;
    virtual Genresult DACOM_API GetPacked(ThornFog8* out) = 0;
    virtual Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                              const float* density) = 0;
};

// Scene entities.
struct IReverbControl : IDAComponent
{
    virtual Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                          float damping) = 0;
    virtual Genresult DACOM_API GetReverb(unsigned int* outEnvironment, float* outVolume,
                                          float* outDecay, float* outDamping) = 0;
};

// Particle system entities.
struct IPSysControl : IDAComponent
{
    virtual Genresult DACOM_API Start() = 0;
    virtual Genresult DACOM_API StopEffect() = 0;
    virtual Genresult DACOM_API Tick(int deltaMs) = 0;
    virtual Genresult DACOM_API SetSparam(float value) = 0;
    virtual Genresult DACOM_API GetSparam(float* outValue) = 0;
};

struct ThornAudio8;

// Sound entities.
struct ISoundControl : IDAComponent
{
    virtual Genresult DACOM_API StartSound(const ThornSoundEventDesc* desc, int timeMs) = 0;
    // The attenuation is added to the fade of the sound.
    virtual Genresult DACOM_API StopSound(const ThornSoundEventDesc* desc) = 0;
    virtual Genresult DACOM_API SetAttenuation(float attenuation) = 0;
    virtual Genresult DACOM_API SetPan(float pan) = 0;
    virtual Genresult DACOM_API GetAttenuation(float* outAttenuation) = 0;
    virtual Genresult DACOM_API GetPan(float* outPan) = 0;
    // Bit i of mask (THORN_AUDIO_BIT_*) selects the i-th field of props.
    virtual Genresult DACOM_API SetAudioProps(const ThornAudio8* props, int mask) = 0;
    virtual Genresult DACOM_API GetAudioProps(ThornAudio8* props, int mask) = 0;
};

// Not implemented by any module (see ILightControl).
struct ISubtitleControl : IDAComponent
{
    virtual Genresult DACOM_API ShowSubtitle(int stringID) = 0;
    virtual Genresult DACOM_API HideSubtitle(int stringID) = 0;
};

// Not implemented by any module (see ILightControl).
struct IUserEventControl : IDAComponent
{
    virtual Genresult DACOM_API StartUserEvent(const ThornUserEventDesc* desc) = 0;
    virtual Genresult DACOM_API StopUserEvent(const ThornUserEventDesc* desc) = 0;
};
