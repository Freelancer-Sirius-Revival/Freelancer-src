// The shield and its generators.
//
// Retail: Common.dll, classes CEShieldGenerator, CEShieldIntruderChecker and CEShield.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"

class CEShield;

// A shield generator. It adds its capacity to a shield and recharges it with the owner's power.
class COMMON_API CEShieldGenerator : public CAttachedEquip
{
public:
    CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                      const Archetype::CShieldGeneratorArchetype* arch, bool missionFlag);
    virtual ~CEShieldGenerator();

    virtual bool IsFunctioning() const override;
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;

    void LinkShield(CEShield* shield);
    bool IsLinked() const;
    void UnLinkShield();
    static CEShieldGenerator* Cast(CEquip* equip)
    {
        return EquipCast<CEShieldGenerator>(equip, EQUIP_TYPE_SHIELD_GEN);
    }
    static const CEShieldGenerator* Cast(const CEquip* equip)
    {
        return EquipCast<CEShieldGenerator>(equip, EQUIP_TYPE_SHIELD_GEN);
    }
    const Archetype::CShieldGeneratorArchetype* ShieldGenArch() const;
    CEShield* GetLinkedShield() const { return m_LinkedShield; }
    void SetLinkedShield(CEShield* shield) { m_LinkedShield = shield; }

private:
    CEShield* m_LinkedShield;
    // Timing::GetGlobalTime() of the last Update, which takes its time step from it instead of dt.
    double m_LastUpdateTime;
};

// Counts the objects inside a shield that is off. Nothing creates one, so m_IntruderChecker of the
// shields is always null.
class CEShieldIntruderChecker : public PhySys::CObjectCB
{
public:
    virtual void Added(CObject* obj) override;
    virtual void Deleted(CObject* obj) override;
    void Attach(const CEShield* shield);

    PhySys::CPhantom* GetPhantom() const { return m_Phantom; }
    void SetPhantom(PhySys::CPhantom* value) { m_Phantom = value; }

private:
    PhySys::CPhantom* m_Phantom;
public:
    int IntruderCount;  // -1 without a phantom
};

// A shield. The linked generators give its hit points and limits. At the offline threshold it goes
// off for the rebuild time.
class COMMON_API CEShield : public CAttachedEquip
{
public:
    CEShield(CEqObj* ownerObj, unsigned short equipID, const Archetype::CShieldArchetype* arch,
             bool missionFlag);
    virtual ~CEShield();

    virtual bool GetEquipDesc(EquipDesc& desc) const;
    // False while the shield is offline.
    virtual bool IsFunctioning() const override;
    // Brings the shield back when the rebuild time is over, and switches it off when the owner is
    // destroyed.
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;
    virtual bool Activate(bool on) override;
    // Limited to the maximum. The shield can go offline or come back.
    virtual void SetHitPoints(float hit) override;
    virtual float GetHitPoints() const override;
    virtual bool Connect(const char* hpName) override;
    virtual bool IsLootable() const override;
    // Has no effect: a shield always disappears.
    virtual void SetFate(DamageEntry::SubObjFate fateValue) override;
    static CEShield* Cast(CEquip* equip) { return EquipCast<CEShield>(equip, EQUIP_TYPE_SHIELD); }
    static const CEShield* Cast(const CEquip* equip) { return EquipCast<CEShield>(equip, EQUIP_TYPE_SHIELD); }
    virtual float GetMaxHitPoints() const override;
    float GetOfflineThreshold() const;
    float GetOfflineRebuildTime() const;
    const Archetype::CShieldGeneratorArchetype* ShieldGenArch() const;
    const Archetype::CShieldArchetype* ShieldArch() const;
    // The average of the generators' modifiers for a weapon type, 1 without generators.
    double GetWeaponModifier(const IDString& weaponType) const;

protected:
    // It calls AddGen and RemGen.
    friend class CEShieldGenerator;

    virtual void Disconnect() override;
    void AddGen(CEShieldGenerator* gen);
    // Counts a generator in the dominant archetype, the rebuild time and the maximum hit points.
    void AddGenLimits(Archetype::CShieldGeneratorArchetype* genArch);
    void RemGen(const CEShieldGenerator* gen);
    // True while the hull is at 0: a static solar in multiplayer until its repair, a ship until its
    // fuse ends.
    bool IsOwnerDestroyed() const;
    // True if the owner is not destroyed, the rebuild time is over and the health is above the
    // threshold.
    bool CanActivate() const;
    // Switches the collisions and sends SHIELD_ONLINE_STATE_CHANGED. Returns m_Online.
    bool ActivateInternal(bool on);  // retail: Activate_Internal

public:
    void AttachIntruderChecker();
    void DestroyIntruderChecker();
    // Ends the rebuild time and sets the hit points to amount.
    void ShieldBatteryBoost(float amount);
    Archetype::CShieldGeneratorArchetype* GetDominantGenArch() const { return m_DominantGenArch; }

private:
    bool m_Online;
    float m_CurrentHitPoints;
    double m_OfflineEndTime;          // a time of Timing::GetGlobalTime()
    std::vector<CEShieldGenerator*> m_Gens;
    // The archetype of the generator with the highest toughness.
    Archetype::CShieldGeneratorArchetype* m_DominantGenArch;
    float m_OfflineThreshold;
    float m_OfflineRebuildTime;
    float m_MaxHitPoints;
    CEShieldIntruderChecker* m_IntruderChecker;
};
