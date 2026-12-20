// CThornCompound: the object a COMPOUND entity is bound to. One engine instance (a room prop's
// or the player's ship) with motions played through DALib::g_Anim, hardpoint connections and a
// transform relative to the script frame with a fixed offset.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#pragma once

// Built by GFScript::SpawnCompound (through ResolveCompoundTarget, ScriptSpawn.cpp).

#include "EngBase/IEngineInstance.h"
#include "Common/Hardpoint.h"
#include "ThornComponent.h"

struct CRoomObject;

// The animation script of a compound that plays no motions (CThornCompound::SetAnimScript).
void* const COMPOUND_NO_ANIM_SCRIPT = reinterpret_cast<void*>((intptr_t)(-1));

struct CThornCompound : CThornComponent
{
    CThornCompound(Csys const& scriptFrame, Csys const& offset, GFScript* owner,
                   ThornEntitySnap const* desc);
    ~CThornCompound() override;

    // ICompoundControl
    Genresult DACOM_API StartMotion(void* desc) override;
    Genresult DACOM_API StopMotion(void* desc) override;
    Genresult DACOM_API ConnectHardpoints(void* desc) override;
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;
    void SetScene(CThornScene* scene) override;
    void SetFlags(unsigned char litAmbient, unsigned char litDynamic, unsigned char fog,
                  unsigned char runningLights) override;

    // The instance, and its hardpoints re-analyzed. GFScript::SpawnCompound calls it.
    void SetInstance(long instance);

    // Every motion slot back to {COMPOUND_NO_PLAYBACK, NO_MOTION_EVENT, 0}.
    void ResetMotionSlots();

    static const int MOTION_SLOTS = 16;

    void SetObject(CRoomObject* value) { m_Object = value; }
    void SetAnimScript(void* value) { m_AnimScript = value; }
    void SetCategory(int value) { m_Category = value; }
    void SetUseScene(unsigned char value) { m_UseScene = value; }

private:
    // The script-frame view of the instance: position and orientation through m_Offset.
    void LocalFromInstance(Vector& outPos, Matrix& outOrient) const;
    // m_Local.Orient * m_Offset.Pos + m_Local.Pos.
    Vector InstancePosFromLocal() const;
    // m_Local.Orient * m_Offset.Orient.
    Matrix InstanceOrientFromLocal() const;


    CRoomObject* m_Object;               // the room object owning m_Instance, or null
    long m_Instance;                     // INVALID_INSTANCE_INDEX until SetInstance
    void* m_AnimScript;                  // IAnimation2 script, COMPOUND_NO_ANIM_SCRIPT = none
    // -1; the spawn's Petal category (GetCategory of the "category" property, 6 for a prop).
    int m_Category;
    unsigned char m_UseScene;           // not written by the ctor (the spawn sets it)
    Csys m_Offset;                       // the instance frame relative to the entity
    Csys m_Local;                        // identity; the last frame the script set
    unsigned long m_Playback[MOTION_SLOTS]; // IAnimation2 playback ids, COMPOUND_NO_PLAYBACK
    int m_EventID[MOTION_SLOTS];         // the START_MOTION's unique id, NO_MOTION_EVENT
    unsigned char m_Playing[MOTION_SLOTS];
    CHardpointSummary m_Hardpoints;       // of m_Instance
};
