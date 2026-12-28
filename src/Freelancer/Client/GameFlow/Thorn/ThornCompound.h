// The object for a COMPOUND entity: a prop or the player's ship.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/Hardpoint.h"
#include "ThornComponent.h"

struct CRoomObject;

void* const COMPOUND_NO_ANIM_SCRIPT = reinterpret_cast<void*>((intptr_t)(-1));

// Also the answer of PlayScript when it fails.
unsigned long const COMPOUND_NO_PLAYBACK = 0xFFFFFFFF;

struct CThornCompound : CThornComponent
{
    CThornCompound(Csys const& scriptFrame, Csys const& offset, GFScript* owner,
                   ThornEntitySnap const* desc);

    Genresult DACOM_API StartMotion(ThornMotionEventDesc const* desc) override;
    Genresult DACOM_API StopMotion(ThornMotionEventDesc const* desc) override;
    Genresult DACOM_API ConnectHardpoints(ThornConnectEventDesc const* desc) override;
    Genresult DACOM_API DisconnectHardpoints(ThornConnectEventDesc const* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;
    void SetScene(CThornScene* scene) override;
    void SetFlags(bool litAmbient, bool litDynamic, bool fog,
                  bool runningLights) override;

    // Also finds the hardpoints of the instance.
    void SetInstance(long instance);

    static const int MOTION_SLOTS = 16;

    void SetObject(CRoomObject* value) { m_Object = value; }
    void SetAnimScript(void* value) { m_AnimScript = value; }
    void SetUseScene(bool value) { m_UseScene = value; }

private:
    struct MotionSlot
    {
        unsigned long Playback = COMPOUND_NO_PLAYBACK; // of g_Anim
        int EventID = -1;                              // unique id of the START_MOTION event
        bool Playing = false;
    };

    // Null when all slots are in use.
    MotionSlot* FindFreeMotion();
    // Null when the event has no slot.
    MotionSlot* FindMotion(int eventID);
    // Also empties the slot.
    void StopMotionSlot(MotionSlot& motion);

    // The pose of the instance, relative to the script frame and without m_Offset.
    void LocalFromInstance(Vector& outPos, Matrix& outOrient) const;
    // The position of the instance for m_Local, relative to the script frame.
    Vector InstancePosFromLocal() const;
    // The same for the orientation.
    Matrix InstanceOrientFromLocal() const;

    CRoomObject* m_Object;               // can be null
    long m_Instance;
    void* m_AnimScript;                  // COMPOUND_NO_ANIM_SCRIPT = none
    bool m_UseScene = false;            // the object uses the ambient colour of the scene
    Csys m_Offset;                       // of the instance relative to the entity
    Csys m_Local;                        // the pose that the script set last
    MotionSlot m_Motions[MOTION_SLOTS];
    CHardpointSummary m_Hardpoints;       // of m_Instance
};
