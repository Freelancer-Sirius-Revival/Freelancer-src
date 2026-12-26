// The game object of a solar.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#pragma once

#include "EquippedObj.h"
#include "Common/FixedString.h"
#include "Common/FLIDMaker.h"
#include "Common/ColorRGB.h"

#include <memory>

class CClientSolarGameobj : public CClientEquippedObj
{
public:
    CClientSolarGameobj();
    ~CClientSolarGameobj() override;

    void Notify(Event code, void* param) override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    float GetPhysicalRadiusAndCenter(Vector& center) override;
    LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, const Transform* xform, void* extra) override;
    void OnSurfaceCollisionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                               const CClientGameobj* other, unsigned short otherSubObjID) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    void Explode(const Vector* pos) override;

    // Reads the client keys of an [Object] section: ring, voice, jump_effect and star.
    void ReadINI(INIReader& reader);

    // A trade lane ring also shows its activation.
    void TradeLaneSolarActivate(bool activate, WorldObjectID shipID);

    // Null for a solar that is no star.
    CStarSphere* StarSphere;
    // False while the trade lane is disrupted.
    bool TradeLaneActive;
    IDString JumpEffectID;             // jump_effect
    std::unique_ptr<JumpGateEffect> GateEffect; // Null while the jump gate is closed.
};

CClientGameobj* ClientGameobjCreateSolar();
