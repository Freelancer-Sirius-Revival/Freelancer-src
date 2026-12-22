// The fuses of the server: CServerFuse and its actions, read from the fuse files. The client has
// its own in Freelancer/Client/Space/Effects/ClientFuse.h.
//
// An object that lights a fuse gets a copy of it.
//
// Retail: Server.dll, classes ServerFuse, ServerFuseAction and subclasses.

#pragma once

#include "Common/Archetype.h"
#include "Common/DamageList.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"

#include <map>

class CSrvEqObj;

// A fuse from the files or a burning copy.
class CServerFuse : public CFuse  // retail: ServerFuse
{
public:
    CServerFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = FUSE_NO_LIFETIME);
    ~CServerFuse() override;

    // Stops at the header of the next [fuse].
    bool Read(INIReader& reader);
    // For all actions.
    void SetOwner(CSrvEqObj* newOwner);

    bool HasDestroyRoot() const { return m_HasDestroyRoot; }

private:
    // Lighting such a fuse means the death of the object.
    bool m_HasDestroyRoot;
};

// An action that knows the object with the fuse.
class CServerFuseAction : public CFuseAction  // retail: ServerFuseAction
{
public:
    CServerFuseAction();
    ~CServerFuseAction() override;

    CSrvEqObj* GetOwner() const { return m_Owner; }
    void SetOwner(CSrvEqObj* value) { m_Owner = value; }

private:
    CSrvEqObj* m_Owner;
};

// CopyArchProperties copies the values from the file, not the state.

// [ignite_fuse] lights another fuse.
class CIgniteFuseAction : public CServerFuseAction  // retail: IgniteFuseAction
{
public:
    CIgniteFuseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    // Also puts out the other fuse.
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CIgniteFuseAction const& other);

private:
    IDString m_FuseID; // fuse
    float m_FuseT;      // fuse_t
};

// [destroy_root] destroys the object.
class CDestroyRootAction : public CServerFuseAction  // retail: DestroyRootAction
{
public:
    CDestroyRootAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
};

// [damage_root] damages the hull.
class CDamageRootAction : public CServerFuseAction  // retail: DamageRootAction
{
public:
    CDamageRootAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageRootAction const& other);

private:
    int m_Hitpoints;    // hitpoints
    // damage_type; false for "absolute"
    bool m_CanKill;
};

// [destroy_group] destroys a collision group, or a random one.
class CDestroyGroupAction : public CServerFuseAction  // retail: DestroyGroupAction
{
public:
    CDestroyGroupAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyGroupAction const& other);

private:
    void PickLivingGroup();

    CacheString m_GroupName; // group_name
    DamageEntry::SubObjFate m_Fate; // fate: debris, disappear
};

// [damage_group] damages a collision group.
class CDamageGroupAction : public CServerFuseAction  // retail: DamageGroupAction
{
public:
    CDamageGroupAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageGroupAction const& other);

private:
    CacheString m_GroupName; // group_name
    int m_Hitpoints;         // hitpoints
    // damage_type; false for "absolute"
    bool m_CanKill;
};

// [destroy_hp_attachment] destroys the equipment on a hardpoint, or on a random one.
// retail: DestroyHardpointAttachmentAction
class CDestroyHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDestroyHardpointAttachmentAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyHardpointAttachmentAction const& other);

private:
    CacheString m_Hardpoint; // hardpoint
    DamageEntry::SubObjFate m_Fate; // fate: debris, disappear, loot
};

// [damage_hp_attachment] damages the equipment on a hardpoint.
// retail: DamageHardpointAttachmentAction
class CDamageHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDamageHardpointAttachmentAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageHardpointAttachmentAction const& other);

private:
    CacheString m_Hardpoint; // hardpoint
    int m_Hitpoints;         // hitpoints
    // damage_type; false for "absolute"
    bool m_CanKill;
};

// [impulse] is an explosion at a hardpoint.
class CImpulseAction : public CServerFuseAction  // retail: ImpulseAction
{
public:
    CImpulseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CImpulseAction const& other);

private:
    CacheString m_Hardpoint; // hardpoint
    float m_Force;           // force
    float m_Radius;          // radius
    float m_Damage;          // damage
    Vector m_PosOffset;      // pos_offset, in the frame of the hardpoint
};

// [tumble] spins a ship without a pilot.
class CTumbleAction : public CServerFuseAction  // retail: TumbleAction
{
public:
    CTumbleAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CTumbleAction const& other);

private:
    void TumbleShip();

    float m_AngDragScale;      // ang_drag_scale
    // turn_throttle_x, turn_throttle_y, turn_throttle_z: lowest and highest value
    Vector m_TurnThrottleLow;
    Vector m_TurnThrottleHigh;
    float m_ThrottleLow;       // throttle, first value
    float m_ThrottleHigh;      // throttle, second value
    bool m_EngineKill;        // engine_kill
};

// [make_invincible]
class CMakeInvincibleAction : public CServerFuseAction  // retail: MakeInvincibleAction
{
public:
    CMakeInvincibleAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CMakeInvincibleAction const& other);

private:
    bool m_TurnOn; // turn_on
};

// [dump_cargo] drops the cargo at a hardpoint.
class CDumpCargoAction : public CServerFuseAction  // retail: DumpCargoAction
{
public:
    CDumpCargoAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDumpCargoAction const& other);

private:
    CacheString m_OriginHardpoint; // origin_hardpoint
};

// All fuses by nickname id. The database owns them.
class ServerFuseDB : public FuseDB
{
public:
    static std::map<unsigned, CServerFuse*>& Get();
    static void Clear();
    static void LoadAll();

private:
    static void LoadFile(char const* path);

    static std::map<unsigned, CServerFuse*> s_Fuses;
};

// "random" as a group or hardpoint name.
extern char const* g_RandomGroupName;
extern char const* g_RandomHardpointName;
