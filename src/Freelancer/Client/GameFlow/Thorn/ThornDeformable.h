// The object for a DEFORMABLE entity: a character with its motions and aims (IK).
//
// Retail: freelancer.exe, Client\Gf\ScriptDeformable.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"
#include "Common/CmnMisc.h"
#include "Decomp/TextOrEmpty.h"

#include <string>

struct CCharacterObject;

struct CThornDeformable : CThornComponent
{
    CThornDeformable(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc);

    Genresult DACOM_API StartMotion(ThornMotionEventDesc const* desc) override;
    Genresult DACOM_API StopMotion(ThornMotionEventDesc const* desc) override;
    Genresult DACOM_API SetFloorHeight(float height) override;
    Genresult DACOM_API AdvanceTime(int deltaMs) override;
    Genresult DACOM_API ConnectHardpoints(ThornConnectEventDesc const* desc) override;
    Genresult DACOM_API DisconnectHardpoints(ThornConnectEventDesc const* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API StartIk(ThornStartIkDesc const* desc, Vector const* position,
                                Matrix const* orientation) override;
    Genresult DACOM_API StopIk(ThornStartIkDesc const* desc) override;
    Genresult DACOM_API UpdateIk(ThornStartIkDesc const* desc, Vector* position,
                                 Matrix* orientation) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    void Stop() override;
    bool FindActor(char const* actorName, VoiceProfileID* outVoiceID,
                   CCharacterObject** outActor) const override;
    InstanceIndex GetEngineInstance() const override;
    void SetScene(CThornScene* scene) override;
    void SetFlags(bool litAmbient, bool litDynamic, bool fog,
                  bool runningLights) override;

    // In world space.
    Csys GetCharacterCsys() const;
    void* GetDeformInstance() const;

    struct MotionSlot
    {
        MotionSlot();

        int Handle;           // of IDeformable::Play
        unsigned ScriptID;     // CreateID of the animation's name
        int EventID;          // unique id of the START_MOTION event
        bool Active;
    };

    struct AimSlot
    {
        AimSlot();

        void* Handle;          // of IDeformable::StartAim
        void const* Key;        // ThornStartIkDesc::Key
        Csys Target;            // in world space; the engine keeps pointers to it
        bool Active;
        bool Started;          // StartAim succeeded
    };

    static const int MOTION_SLOTS = 32;
    static const int AIM_SLOTS = 32;

    void SetCharacter(CCharacterObject* value) { m_Character = value; }
    // Copies name.
    void SetActorName(char const* name) { m_ActorName = TextOrEmpty(name); }

private:
    // Null when all slots are in use.
    MotionSlot* FindFreeMotion();
    AimSlot* FindFreeAim();
    // Null when the event has no slot.
    MotionSlot* FindMotion(int eventID);
    AimSlot* FindAim(void const* key);
    // Ends the motion and empties its slot.
    void ReleaseMotion(MotionSlot& motion);

    CCharacterObject* m_Character;       // never null after the script created the object
    std::string m_ActorName;
    float m_FloorHeight;
    MotionSlot m_Motions[MOTION_SLOTS];
    AimSlot m_Aims[AIM_SLOTS];
};
