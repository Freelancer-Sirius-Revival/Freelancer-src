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
    bool Find(WorldObjectID const& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    float GetPhysicalRadiusAndCenter(Vector& center) override;
    LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, Transform const* xform, void* extra) override;
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, unsigned short subObjID,
                               CClientGameobj const* other, unsigned short otherSubObjID) override;
    void OnMunitionHit(ClientCollisionRecord const* contact, unsigned short subObjID,
                       CClientGameobj const* munition) override;
    void Explode(Vector const* pos) override;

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
