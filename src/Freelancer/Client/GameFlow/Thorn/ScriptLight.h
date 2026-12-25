// The objects for the LIGHT entities of a Thorn script, and the choice of the lights nearest to an
// object.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#pragma once

// A CThornLight owns an engine light and registers it, so that the room uses it. A
// CThornLightReference forwards to the light of the same name in a running script.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"

struct GFLightWrapper;

// The lights of all running scripts, at most 64. The room adds the enabled ones to its own lights
// each frame.

// The number of slots, used or not.
int GFLightRegistryCount();

// Null for an empty or disabled slot.
GFLightWrapper* GFLightRegistryGet(int index);

// Returns the slot, or -1 when all are taken.
int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on);

void GFLightRegistrySetEnabled(int index, bool on);
bool GFLightRegistryIsEnabled(int index);

void GFLightRegistryRemove(int index);

struct CEngineLight;
struct D3DLight8;
class Csys;

// An engine light and its light group.
struct GFLightWrapper
{
    CEngineLight* Light;
    unsigned char Group;
};

// direction is relative to frame12.
GFLightWrapper* GFLightWrapperCreate(Csys const* frame12, D3DLight8 const* source,
                                      Vector const* direction, unsigned char group);

// Sets *field to null, which can be null already.
void GFLightWrapperDestroy(GFLightWrapper** field);

// The score of a light at pos3. Returns false for a light with range 0. A directional light scores
// 3, a point light 2 - distance^2 / range^2. A spot light that does not reach pos3 uses the cosine
// of the angle in place of the 2. radius is not used.
bool GFLightScore(D3DLight8 const* light, Vector const* lightPos3, Vector const* dir3,
                  float const* pos3, float radius, float* outScore);

// Sorts the lights of group by score, best first. *outCount is the number of entries to clear at
// the start and the number of lights, at most maxCount, at the end. The arrays need room for count
// lights.
void GFLightsSelectNearest(GFLightWrapper* const* list, int count, float const* pos3,
                           float radius, unsigned char group, int maxCount,
                           CEngineLight** outLights, float* outScores, int* outCount);

// Applies the four best lights of group at the position of instance.
struct ICamera;
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera);

struct CThornLight : CThornComponent
{
    CThornLight(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc);

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(D3DLight8 const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector const* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(D3DLight8* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

private:
    // Turns the engine light to m_Direction in m_Orient.
    void PushLightOrientation();

    GFLightWrapper* m_Wrapper;
    int m_RegistryIndex;        // -1 = none
    Matrix m_Orient;            // relative to the script frame
    Vector m_Direction;         // relative to m_Orient
};

struct CThornLightReference : CThornReference
{
    CThornLightReference(Csys const& scriptFrame, GFScript* owner,
                         ThornEntitySnap const* desc);

    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(D3DLight8 const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector const* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(D3DLight8* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

};
