// CThornComponent, the base of the objects that a Thorn script moves, and CThornReference.
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

// The object of an entity. It implements all control interfaces of Controls.h, with one reference
// count, and answers THORN_SLOT_NOT_IMPLEMENTED for those that the entity type does not support.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "Common/IDTypes.h"
#include "Thorn/Controls.h"
#include "Thorn/Thorn.h"

#include <string>

struct CCharacterObject;
struct CThornScene;
struct GFScript;
struct ICamera;

static const Genresult THORN_SLOT_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;

static const Genresult THORN_REFERENCE_MISSING = (Genresult)(-1);

struct CThornComponent : ICompoundControl,
                         ISoundControl,
                         IIKControl,
                         IGeoTransformControl,
                         ICameraControl,
                         ID3DLightControl,
                         IPSysControl,
                         IFogControl,
                         IReverbControl
{
    CThornComponent(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    virtual ~CThornComponent();

    // Finds each of the nine interfaces.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // ICompoundControl
    Genresult DACOM_API StartMotion(const ThornMotionEventDesc* desc) override;
    Genresult DACOM_API StopMotion(const ThornMotionEventDesc* desc) override;
    Genresult DACOM_API SetFloorHeight(float height) override;
    Genresult DACOM_API AdvanceTime(int deltaMs) override;
    Genresult DACOM_API ConnectHardpoints(const ThornConnectEventDesc* desc) override;
    Genresult DACOM_API DisconnectHardpoints(const ThornConnectEventDesc* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, const char* name,
                                          Transform* outXform) override;
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;
    Genresult DACOM_API SetTransform(const Transform* transform) override;
    Genresult DACOM_API GetTransform(Transform* outTransform) override;

    // ISoundControl
    Genresult DACOM_API StartSound(const ThornSoundEventDesc* desc, int timeMs) override;
    Genresult DACOM_API StopSound(const ThornSoundEventDesc* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(const ThornAudio8* props, int mask) override;
    Genresult DACOM_API GetAudioProps(ThornAudio8* props, int mask) override;

    // IIKControl
    Genresult DACOM_API StartIk(const ThornStartIkDesc* desc, const Vector* position,
                                const Matrix* orientation) override;
    Genresult DACOM_API StopIk(const ThornStartIkDesc* desc) override;
    Genresult DACOM_API UpdateIk(const ThornStartIkDesc* desc, Vector* position,
                                 Matrix* orientation) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient) override;

    // ICameraControl
    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetAspect(const float* aspect) override;
    Genresult DACOM_API SetNear(const float* nearPlane) override;
    Genresult DACOM_API SetFar(const float* farPlane) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetAspect(float* outAspect) const override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    // ID3DLightControl
    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(const D3DLight8* d3dLight) override;
    Genresult DACOM_API SetDirection(const Vector* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(D3DLight8* outD3dLight) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    // IPSysControl
    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API Tick(int deltaMs) override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    // IFogControl
    Genresult DACOM_API SetOn(bool on) override;
    Genresult DACOM_API GetOn(bool* outOn) override;
    Genresult DACOM_API SetColor(const int* rgb) override;
    Genresult DACOM_API GetColor(int* outRGB) override;
    Genresult DACOM_API SetRange(float start, float end, float density) override;
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;
    Genresult DACOM_API SetTableMode(bool table, unsigned int mode) override;
    Genresult DACOM_API GetTableMode(bool* outTable,
                                     unsigned int* outMode) override;
    Genresult DACOM_API SetPacked(const ThornFog8* packed) override;
    Genresult DACOM_API GetPacked(ThornFog8* out) override;
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override;

    // IReverbControl
    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;
    Genresult DACOM_API GetReverb(unsigned int* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;

    // The script ends: releases what the entity uses.
    virtual void Stop();
    // Called when all objects of the script exist. table can have null entries.
    virtual void SetSpawnTable(CThornComponent** table, int count);
    // Only a character answers true, when actorName is its name.
    virtual bool FindActor(const char* actorName, VoiceProfileID* outVoiceID, CCharacterObject** outActor) const;
    // INVALID_INSTANCE_INDEX for entities without one.
    virtual InstanceIndex GetEngineInstance() const = 0;
    virtual void DrawEffects(ICamera* camera);
    // The scene whose ambient colour the object uses, or null.
    virtual void SetScene(CThornScene* scene);
    virtual void SetFlags(bool litAmbient, bool litDynamic, bool fog,
                          bool runningLights);
    // Sends the values to the sound again, after a change of the audio fade.
    virtual void RefreshSound();
    // The background music or ambient sound of the room.
    virtual bool IsBackgroundSound() const;

    // False for references.
    bool MatchesEntity(ThornEntityType type, const char* name) const;

    // Connects hardpoint hpB of the entity indexB to hardpoint hpA of the entity indexA. Logs an
    // error when it fails.
    void ConnectEntityHardpoints(int indexA, const char* hpA, int indexB, const char* hpB);
    // Logs an error when it fails.
    void DisconnectEntityHardpoints(int indexA, const char* hpA, int indexB, const char* hpB);

    const Csys& GetFrame() const { return m_Frame; }
    GFScript* GetOwner() const { return m_Owner; }
    const char* GetName() const { return m_Name.c_str(); }

private:
    unsigned long m_RefCount;
    Csys m_Frame;               // of the script
    GFScript* m_Owner;
    int m_Type;                 // THORN_ENTITY_*
    std::string m_Name;
    bool m_Reference;          // names an entity of another script
};

// Forwards to an entity of another script. Without a target the functions return
// THORN_REFERENCE_MISSING.
struct CThornReference : CThornComponent
{
    // The caller or the derived constructor sets the target.
    CThornReference(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    Genresult DACOM_API SetTransform(const Transform* transform) override;
    Genresult DACOM_API GetTransform(Transform* outTransform) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

    CThornComponent* GetTarget() const { return m_Target; }
    void SetTarget(CThornComponent* value) { m_Target = value; }

private:
    CThornComponent* m_Target; // can be null
};
