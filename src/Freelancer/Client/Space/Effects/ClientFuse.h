// The fuses on the client and their actions.
//
// Retail: freelancer.exe, Client\Space.

#pragma once

// The client reads the fuse files (FuseDB::s_FuseINIFiles) into its own list with its own action
// classes. A ship lights a fuse by copying it (CClientEquippedObj::LightFuse).

#include "EffectCompanion.h"
#include "Common/Archetype.h"
#include "Common/Explosion.h"
#include "EffectBase.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"

#include <map>
#include <vector>

class CClientGameobj;
class INIReader;
struct CObject;
struct EffectArch;

// A fuse from the file, or a burning copy of it on an object.
class CClientFuse : public CFuse
{
public:
    CClientFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = FUSE_NO_LIFETIME);
    // Copies the actions too.
    CClientFuse(CClientFuse const& other);
    ~CClientFuse() override;

    // [fuse] and the sections of its actions.
    bool Read(INIReader& reader);
    // For the fuse and all its actions.
    void BindHost(CClientGameobj* newHost);

private:
    CClientGameobj* m_Host;
};

// The base class of the actions.
class CClientFuseAction : public CFuseAction
{
public:
    CClientFuseAction();
    ~CClientFuseAction() override;

    CClientGameobj* GetHost() const { return m_Host; }
    void SetHost(CClientGameobj* value) { m_Host = value; }

private:
    CClientGameobj* m_Host;

protected:
    // A sub-object is gone. The action can trigger again when none is left.
    void UnTriggerAndSettle(unsigned short subObjID);
};

// CopyArchProperties copies the values from the file, for Clone.

// [start_explosion]
class CStartExplosionAction : public CClientFuseAction
{
public:
    CStartExplosionAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // Holds a reference to the explosion.
    int Load() override;
    int UnLoad() override;
    // Once, at the hardpoint plus pos_offset. The explosion must have the process PROCESS_NONE.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartExplosionAction const& other);

private:
    IDString m_Explosion;
    CacheString m_Hardpoint;
    Vector m_PosOffset;
    Archetype::Explosion* m_ExplosionArch;      // null until Load
};

// [start_cam_particles]
class CStartCameraParticlesAction : public CClientFuseAction
{
public:
    CStartCameraParticlesAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // Holds a reference to the effect.
    int Load() override;
    int UnLoad() override;
    // Once: particles around the camera.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartCameraParticlesAction const& other);

private:
    IDString m_Effect;
    EffectArch* m_EffectArch;  // null until Load
};

// hardpoint of [start_effect], with its offsets.
struct StartEffectHardpoint
{
    CacheString Hardpoint;
    Matrix Orientation;    // ori_offset
    Vector PosOffset;      // pos_offset
};

// [start_effect]
class CStartEffectAction : public CClientFuseAction
{
public:
    CStartEffectAction();
    // Ends the effect.
    ~CStartEffectAction() override;

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // Holds a reference to the effect.
    int Load() override;
    int UnLoad() override;
    // Once, at a random hardpoint of the list that the host has.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartEffectAction const& other);

private:
    IDString m_Effect;
    bool m_Attached;                                 // the effect moves with the host
    std::vector<StartEffectHardpoint> m_Hardpoints;
    EffectArch* m_EffectArch;                        // null until Load
    // Empty without an attached effect.
    EffectCompanion m_Companion;

    // The steps of Trigger.
    bool ResolveHardpoint(StartEffectHardpoint const& entry, long& outEngineIndex,
                          Transform& outLocal) const;
    bool PickHardpoint(long& outEngineIndex, Transform& outLocal) const;
    void StartOnHost();
};

// [impulse]
class CClientImpulseAction : public CClientFuseAction
{
public:
    CClientImpulseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // Once: pushes the debris around the hardpoint away.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CClientImpulseAction const& other);

private:
    // Not copied by CopyArchProperties.
    CacheString m_Hardpoint;
    float m_Force;
    float m_Radius;          // metres
    Vector m_PosOffset;

    // The steps of Trigger.
    void PushAway(CObject* obj, Vector const& pos) const;
    void PushNearbyDebris() const;
};

// [ignite_fuse]
class CClientIgniteFuseAction : public CClientFuseAction
{
public:
    CClientIgniteFuseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    int Load() override;
    int UnLoad() override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CClientIgniteFuseAction const& other);

private:
    IDString m_FuseID;  // fuse
    bool m_FuseLoaded;
};

// The fuses of the fuse files by nickname id. Derives from FuseDB for the list of the files.
class ClientFuseDB : public FuseDB
{
public:
    static std::map<unsigned, CClientFuse*>& Get();
    static void Clear();
    static void LoadAll();

    // Null for an unknown fuse.
    static CClientFuse* Find(unsigned fuseID);

private:
    static void LoadFile(char const* path);

    static std::map<unsigned, CClientFuse*> s_Fuses;
};
