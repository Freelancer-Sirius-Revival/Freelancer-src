// The bases of the equipment classes, EquipTraverser and EquipManager.
//
// Retail: Common.dll, Common\CExternalEquip.cpp (and the CEquip classes).

#include "Common/Equip.h"
#include "Common/GoodList.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    // The types that each list of EquipManager holds, and the types of the classes CExternalEquip
    // and CInternalEquip. Lights and attached effects are external equipment, but they are in the
    // internal list.
    const unsigned INTERNAL_LIST_MASK = EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_CARGO |
                                       EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE;
    const unsigned EXTERNAL_LIST_MASK = ~INTERNAL_LIST_MASK;
    const unsigned EXTERNAL_EQUIP_MASK = EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | ATTACHED_EQUIP_MASK;
    const unsigned INTERNAL_EQUIP_MASK = EQUIP_TYPE_CARGO | EQUIP_TYPE_ENGINE | EQUIP_TYPE_POWER |
                                        EQUIP_TYPE_SCANNER | EQUIP_TYPE_TRACTOR | EQUIP_TYPE_REPAIR_DROID |
                                        EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE | EQUIP_TYPE_ARMOR;
    static_assert(INTERNAL_LIST_MASK == 0xc10003 && EXTERNAL_LIST_MASK == 0xff3efffc &&
                      EXTERNAL_EQUIP_MASK == 0x1fe3 && INTERNAL_EQUIP_MASK == 0x1ff0000,
                  "the retail traverser masks");
    constexpr double HEALTH_SYNC_TOLERANCE = 0.001;

    // For the ids and a nickname.
    char s_IdentifyEquipmentBuf[192];

    // The first item behind `after`, or the first of the list if `after` is null. An item that is
    // no longer in the list ends the walk of that list.
    template <typename Iterator>
    CEquip* FindMatching(Iterator position, Iterator end, CEquip* after, unsigned typeMask,
                         bool includeDestroyed)
    {
        bool skip = after != nullptr;
        for (; position != end; ++position)
        {
            CEquip* equip = *position;
            if (skip)
            {
                if (equip == after)
                    skip = false;
                continue;
            }
            if (equip == nullptr)
                continue;
            if ((typeMask & equip->GetType()) == 0)
                continue;
            if (!includeDestroyed && equip->IsDestroyed())
                continue;
            return equip;
        }
        return nullptr;
    }

    struct WalkedList
    {
        std::list<CEquip*> const& Items;
        unsigned TypeMask;      // the types in this list
        int State;              // the walk's State in this list

        bool IsSkipped(EquipTraverser const& walk) const
        {
            return Items.empty() || (walk.TypeMask & TypeMask) == 0;
        }

        CEquip* FindNext(EquipTraverser const& walk, bool backwards) const
        {
            bool const includeDestroyed = walk.IncludeDestroyed != 0;
            if (backwards)
                return FindMatching(Items.rbegin(), Items.rend(), walk.Current, walk.TypeMask, includeDestroyed);
            return FindMatching(Items.begin(), Items.end(), walk.Current, walk.TypeMask, includeDestroyed);
        }
    };

    // The next item of the two lists. After the last one the walk starts again.
    CEquip* WalkLists(EquipTraverser& walk, WalkedList const& first, WalkedList const& second, bool backwards)
    {
        if (first.Items.empty() && second.Items.empty())
            return nullptr;

        if (walk.State == EquipTraverser::STATE_START)
        {
            walk.State = first.IsSkipped(walk) ? EquipTraverser::STATE_SECOND_LIST : first.State;
            walk.Current = nullptr;
        }
        if (walk.State == first.State)
        {
            walk.Current = first.FindNext(walk, backwards);
            if (walk.Current != nullptr)
                return walk.Current;
            walk.State = EquipTraverser::STATE_SECOND_LIST;
        }
        if (walk.State == EquipTraverser::STATE_SECOND_LIST)
        {
            walk.State = second.IsSkipped(walk) ? EquipTraverser::STATE_START : second.State;
            walk.Current = nullptr;
        }
        if (walk.State == second.State)
        {
            walk.Current = second.FindNext(walk, backwards);
            if (walk.Current != nullptr)
                return walk.Current;
            walk.State = EquipTraverser::STATE_START;
        }
        return nullptr;
    }
} // namespace

CEquip::CEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
{
    m_Owner = ownerObj;
    m_ID = equipID;
    m_Arch = const_cast<Archetype::CEquipmentArchetype*>(archObj);
    m_Active = 0;
    m_Destroyed = 0;
    m_Mission = missionFlag ? 1 : 0;
    m_Type = typeBits;
    m_ServerNotify = nullptr;
    m_ClientNotify = nullptr;
}

// Retail: 0x06286d60
CEquip::CEquip()
{
    m_Owner = nullptr;
    m_ID = SUBOBJ_ID_NONE;
    m_Arch = nullptr;
    m_Active = 0;
    m_Mission = 0;
    m_Type = EQUIP_TYPE_NONE;
    m_ServerNotify = nullptr;
    m_ClientNotify = nullptr;
}

// Retail: 0x0629adb0
CEquip::~CEquip()
{
}

// Retail: 0x062fd560
void* CEquip::operator new(size_t size) noexcept
{
    return malloc(size);
}

// Retail: 0x062fd570
void CEquip::operator delete(void* block)
{
    free(block);
}

void CEquip::ConnectServerEquip(INotify* notifyParam)
{
    m_ServerNotify = notifyParam;
}

void CEquip::ConnectClientEquip(INotify* notifyParam)
{
    m_ClientNotify = notifyParam;
}

// Retail: 0x0629afe0
void CEquip::NotifyDisconnecting(INotify* notifyParam)
{
    if (m_ServerNotify == notifyParam)
    {
        m_ServerNotify = nullptr;
        return;
    }
    if (m_ClientNotify == notifyParam)
    {
        m_ClientNotify = nullptr;
    }
}

// Retail: 0x0629b010
void CEquip::Notify(INotify::Event code, void* param)
{
    if (m_ServerNotify != nullptr)
        m_ServerNotify->Notify(code, param);
    if (m_ClientNotify != nullptr)
        m_ClientNotify->Notify(code, param);
}

bool CEquip::IsActive() const
{
    return m_Active != 0;
}

// Retail: 0x06286d10
bool CEquip::IsDestroyed() const
{
    return m_Destroyed != 0;
}

// Retail: 0x06286d20
bool CEquip::IsFunctioning() const
{
    if (IsActive())
    {
        if (!IsDisabled() && !IsDestroyed())
            return true;
    }
    return false;
}

// Retail: 0x0629aed0
bool CEquip::Activate(bool on)
{
    // The event comes before the change.
    if (on)
    {
        if (m_Active == 0)
        {
            Notify(INotify::EQUIP_ACTIVATING, nullptr);
        }
        m_Active = 1;
    }
    else
    {
        if (m_Active != 0)
        {
            Notify(INotify::EQUIP_DEACTIVATING, nullptr);
        }
        m_Active = 0;
    }
    return IsActive();
}

// Retail: 0x0629af40
void CEquip::Destroy()
{
    m_Destroyed = 1;
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}

// Retail: 0x0629af70
float CEquip::GetMaxHitPoints() const
{
    return m_Arch->HitPts;
}

// Retail: 0x062ed730
void CEquip::SetHitPoints(float hit)
{
    (void)hit;
}

bool CEquip::IsDisabled() const
{
    return false;
}

bool CEquip::EnableController()
{
    return false;
}

bool CEquip::DisableController()
{
    return false;
}

bool CEquip::IsControllerEnabled() const
{
    return false;
}

// Retail: 0x0629ae00
bool CEquip::Update(float dt, unsigned flags)
{
    (void)dt;
    (void)flags;
    return !IsDestroyed();
}

// Retail: 0x0629af80
float CEquip::GetHitPoints() const
{
    return GetMaxHitPoints();
}

// Retail: 0x0629af90
double CEquip::GetRelativeHealth() const
{
    float const maxHit = GetMaxHitPoints();
    if (maxHit == 0.0f)
        return 0.0f;
    return (double)GetHitPoints() / (double)maxHit;
}

// Retail: 0x06286d50
bool CEquip::IsTemporary() const
{
    return m_Mission != 0;
}

// Retail: 0x0629adc0
bool CEquip::CanDelete() const
{
    // A solar keeps its destroyed equipment.
    if (m_Owner != nullptr && IsObjectClass(m_Owner, CObject::CLASS_SOLAR))
        return false;
    return IsDestroyed();
}

// Retail: 0x0629ade0
bool CEquip::IsLootable() const
{
    // Only equipment that is a good can become loot.
    if (m_Arch->Lootable)
        return Arch2Good(m_Arch->GetID()) != 0;
    return false;
}

// Changes only these three flags.
// Retail: 0x0629ae80
void CEquip::GetStatus(EquipStatus& outStatus) const
{
    if (IsDestroyed())
        outStatus.Flags |= EQUIP_STATUS_FLAG_DESTROYED;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_DESTROYED;

    if (IsActive())
        outStatus.Flags |= EQUIP_STATUS_FLAG_ACTIVE;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_ACTIVE;

    if (IsDisabled())
        outStatus.Flags |= EQUIP_STATUS_FLAG_DISABLED;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_DISABLED;
}

// Retail: 0x0632c0c0
bool CEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    (void)outPos;
    (void)outMatrix;
    return false;
}

// Retail: 0x062ed730
void CEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    (void)subObjID;
}

// Retail: 0x0629ae10
bool CEquip::GetEquipDesc(EquipDesc& desc) const
{
    if (IsDestroyed())
        return false;
    desc.SetID(m_ID);
    desc.SetStatus(GetRelativeHealth());
    desc.SetArchID(m_Arch->GetID());
    desc.Count = 1;
    desc.SetEquipped(true);
    desc.Mission = m_Mission;
    return true;
}

unsigned CEquip::GetType() const
{
    return m_Type;
}

// Retail: 0x06286d00
unsigned short CEquip::GetID() const
{
    return m_ID;
}

// Retail: 0x0629fb90
Archetype::CEquipmentArchetype const* CEquip::EquipArch() const
{
    return m_Arch;
}

// Retail: 0x062d1ad0
CEqObj* CEquip::GetOwner() const
{
    return m_Owner;
}

// Retail: 0x0629b040
char const* CEquip::IdentifyEquipment() const
{
    _snprintf(s_IdentifyEquipmentBuf, sizeof(s_IdentifyEquipmentBuf), "ID(0x%X) EQ_ID(0x%X) EQ_ARCH(%s)",
              m_Owner->GetID(), (unsigned)m_ID, m_Arch->Nickname.GetLogString());
    s_IdentifyEquipmentBuf[sizeof(s_IdentifyEquipmentBuf) - 1] = '\0';
    return s_IdentifyEquipmentBuf;
}

CInternalEquip::CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x0629f2f0
CInternalEquip::~CInternalEquip()
{
}

// Retail: 0x0629f300
bool CInternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    bool result = CEquip::GetEquipDesc(desc);
    desc.MakeInternal();
    return result;
}

// Retail: 0x0629f320
CInternalEquip* __cdecl CInternalEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & INTERNAL_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CInternalEquip*>(equip);
}

// Retail: 0x0629f320
CInternalEquip const* __cdecl CInternalEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CExternalEquip::CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
    m_HardpointName.Clear();
    m_ConnectionIndex = (int)INVALID_INSTANCE_INDEX;
}

// Retail: 0x0629ed10
CExternalEquip::~CExternalEquip()
{
}

// Retail: 0x0629ed30
bool CExternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    bool result = CEquip::GetEquipDesc(desc);
    desc.SetHardpoint(m_HardpointName);
    return result;
}

// Retail: 0x0629ed60
bool CExternalEquip::IsDestroyed() const
{
    if (!IsConnected())
        return true;
    return m_Destroyed != 0;
}

// Retail: 0x0629ed80
bool CExternalEquip::IsConnected() const
{
    return GetParentConnector(false) != INVALID_INSTANCE_INDEX;
}

// Retail: 0x0629eed0
long CExternalEquip::GetParentConnector(bool search) const
{
    // Without a hit the result is what FindHardpoint left.
    if (!search)
        return m_ConnectionIndex;
    long hitInst = INVALID_INSTANCE_INDEX;
    if (FindHardpoint(m_Owner->GetIndex(), m_HardpointName.Value, hitInst))
        return hitInst;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: CExternalEquip: Object (%s) missing hardpoint (%s) for item (%s)\n",
          __FILE__, __LINE__, m_Owner->GetArchetype()->Nickname.GetLogString(),
          m_HardpointName.Value, m_Arch->Nickname.GetLogString());
    return hitInst;
}

// Retail: 0x0629ef60
bool CExternalEquip::GetHardPointInfo(HardpointInfo& info) const
{
    // Searches only the part with the hardpoint, not its children.
    if (GetParentConnector(false) == INVALID_INSTANCE_INDEX)
        return false;

    ArchetypeIndex handle = DALib::g_Engine->GetInstanceArchetype(GetParentConnector(false));

    NameKey key;
    key.Name = m_HardpointName.Value;
    key.CRC = DACOM_CRC::GetCRC32(m_HardpointName.Value);
    const bool hit = DALib::g_Hardpoint->GetHardpoint(handle, &key, &info);

    DALib::g_Engine->ReleaseHandle(handle);

    return hit;
}

// Retail: 0x0629ee00
bool CExternalEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    if (!IsConnected())
        return false;

    HardpointInfo buf;
    if (!GetHardPointInfo(buf))
        return false;

    Transform const* xformPtr = DALib::g_Engine->GetInstanceTransform(m_ConnectionIndex);

    if (outPos != nullptr)
    {
        *outPos = TransformPoint(*xformPtr, buf.Position);
    }

    if (outMatrix != nullptr)
    {
        *outMatrix = MultiplyMatrices(xformPtr->rotation, buf.Orient);
    }

    return true;
}

// Retail: 0x0629efe0
bool CExternalEquip::GetVelocity(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (IsConnected())
        out = m_Owner->GetVelocity();
    return false;
}

// Retail: 0x0629f030
bool CExternalEquip::GetCenterOfMass(Vector& out) const
{
    out = {0.0f, 0.0f, 0.0f};
    if (!IsConnected())
        return false;

    long const connIdx = GetParentConnector(false);
    const Vector* pos = DALib::g_Engine->GetInstancePosition(connIdx);
    out.x = pos->x;
    out.y = pos->y;
    out.z = pos->z;
    return false;
}

// Retail: 0x0629eda0
bool CExternalEquip::Connect(char const* hpName)
{
    m_HardpointName.Value = StringAlloc(hpName, false);
    m_ConnectionIndex = (int)(GetParentConnector(true));
    if (m_ConnectionIndex == INVALID_INSTANCE_INDEX)
    {
        Disconnect();
        return false;
    }
    return true;
}

// Retail: 0x0629ede0
void CExternalEquip::Disconnect()
{
    m_ConnectionIndex = (int)INVALID_INSTANCE_INDEX;
}

// Retail: 0x0629edf0
void CExternalEquip::Destroy()
{
    CEquip::Destroy();
    Disconnect();
}

// Retail: 0x062927f0
CacheString CExternalEquip::GetParentHPName() const
{
    return m_HardpointName;
}

CExternalEquip* __cdecl CExternalEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & EXTERNAL_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CExternalEquip*>(equip);
}

CExternalEquip const* __cdecl CExternalEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629b970
EquipTraverser::EquipTraverser()
{
    TypeMask = ALL_EQUIP_TYPES;
    IncludeDestroyed = 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x0629b990
EquipTraverser::EquipTraverser(int typeMaskValue)
{
    TypeMask = (unsigned)typeMaskValue;
    IncludeDestroyed = 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x0629b9b0
EquipTraverser::EquipTraverser(int typeMaskValue, bool includeDestroyedValue)
{
    TypeMask = (unsigned)typeMaskValue;
    IncludeDestroyed = includeDestroyedValue ? 1 : 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x06287200
void EquipTraverser::Restart()
{
    State = STATE_START;
}

EquipManager::EquipManager()
    : m_Owner(nullptr)
    , m_DecayingCargoCount(0)
{
}

EquipManager::~EquipManager()
{
    Clear();
}

bool EquipManager::Init(CEqObj* ownerObj)
{
    if (m_Owner == nullptr)
        m_Owner = ownerObj;
    return m_Owner != nullptr;
}

// Retail: 0x0629b210
bool EquipManager::AddNewEquipment(CEquip* equip)
{
    if ((equip->GetType() & INTERNAL_LIST_MASK) == 0)
    {
        m_External.push_back(equip);
    }
    else
    {
        m_Internal.push_back(equip);
    }

    if (equip->GetType() == EQUIP_TYPE_CARGO &&
        static_cast<CECargo*>(equip)->GetDecayDamagePerSecond() != 0.0f)
        m_DecayingCargoCount += 1;
    return true;
}

// Retail: 0x0629b2b0
void EquipManager::Clear()
{
    Clear(m_Internal);
    Clear(m_External);
    m_DecayingCargoCount = 0;
}

// Retail: 0x0629b860
void __cdecl EquipManager::Clear(std::list<CEquip*>& list)
{
    for (CEquip*& entry : list)
    {
        CEquip* equip = entry;
        entry = nullptr;
        delete equip;
    }
    list.clear();
}

// Retail: 0x0629b380
int EquipManager::CleanUp()
{
    int internalRemoved = CleanUp(m_Internal);
    int externalRemoved = CleanUp(m_External);
    return internalRemoved + externalRemoved;
}

// Retail: 0x0629b8c0
int EquipManager::CleanUp(std::list<CEquip*>& list)
{
    int removed = 0;
    std::list<CEquip*>::iterator it = list.begin();
    while (it != list.end())
    {
        CEquip* equip = *it;
        if (!equip->CanDelete())
        {
            ++it;
            continue;
        }
        if (equip->GetType() == EQUIP_TYPE_CARGO &&
            static_cast<CECargo*>(equip)->GetDecayDamagePerSecond() != 0.0f)
            m_DecayingCargoCount -= 1;
        it = list.erase(it);
        delete equip;
        ++removed;
    }
    return removed;
}

// Retail: 0x06286f90
int EquipManager::Size() const
{
    return (int)(m_Internal.size() + m_External.size());
}

// Retail: 0x06286fa0
bool EquipManager::HasDecayingCargo() const
{
    return m_DecayingCargoCount > 0;
}

// Retail: 0x0629b720
CEquip* EquipManager::FindFirst(unsigned typeMask)
{
    EquipTraverser walk((int)typeMask);
    return Traverse(walk);
}

// Retail: 0x0629b430
CEquip const* EquipManager::Traverse(EquipTraverser& walk) const
{
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

// Retail: 0x0629b530
CEquip const* EquipManager::ReverseTraverse(EquipTraverser& walk) const
{
    return const_cast<EquipManager*>(this)->ReverseTraverse(walk);
}

// Retail: 0x0629b720
CEquip const* EquipManager::FindFirst(unsigned typeMask) const
{
    EquipTraverser walk((int)typeMask);
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

CEquip* EquipManager::Traverse(EquipTraverser& walk)
{
    return WalkLists(walk, {m_External, EXTERNAL_LIST_MASK, EquipTraverser::STATE_EXTERNAL},
                     {m_Internal, INTERNAL_LIST_MASK, EquipTraverser::STATE_INTERNAL}, false);
}

// Retail: 0x0629b540
CEquip* EquipManager::ReverseTraverse(EquipTraverser& walk)
{
    return WalkLists(walk, {m_Internal, INTERNAL_LIST_MASK, EquipTraverser::STATE_INTERNAL},
                     {m_External, EXTERNAL_LIST_MASK, EquipTraverser::STATE_EXTERNAL}, true);
}

// Retail: 0x0629b640
CExternalEquip* EquipManager::FindByHardpoint(CacheString const& hardpoint)
{
    EquipTraverser walk((int)EXTERNAL_EQUIP_MASK);
    for (;;)
    {
        CEquip* equip = Traverse(walk);
        if (equip == nullptr)
            return nullptr;
        CExternalEquip* ext = static_cast<CExternalEquip*>(equip);
        if (CallDacomStricmp(ext->GetParentHPName().Value, hardpoint.Value) == 0)
            return ext;
    }
}

// Retail: 0x0629b640
CExternalEquip const* EquipManager::FindByHardpoint(CacheString const& hardpoint) const
{
    return const_cast<EquipManager*>(this)->FindByHardpoint(hardpoint);
}

// Retail: 0x0629b6d0
CEquip* EquipManager::FindByID(unsigned short equipID)
{
    for (CEquip* equip : m_External)
    {
        if (equip->GetID() == equipID)
            return equip;
    }
    for (CEquip* equip : m_Internal)
    {
        if (equip->GetID() == equipID)
            return equip;
    }
    return nullptr;
}

CEquip const* EquipManager::FindByID(unsigned short equipID) const
{
    return const_cast<EquipManager*>(this)->FindByID(equipID);
}

// Retail: 0x0629b3a0
unsigned short EquipManager::InstToSubObjID(long instance) const
{
    if (instance == INVALID_INSTANCE_INDEX)
        return SUBOBJ_ID_NONE;

    EquipTraverser walk((int)ATTACHED_EQUIP_MASK);
    CEquip const* equip = Traverse(walk);
    while (equip != nullptr)
    {
        if (static_cast<CAttachedEquip const*>(equip)->IsInstOnEquip(instance))
            return equip->GetID();
        equip = Traverse(walk);
    }
    return SUBOBJ_ID_NONE;
}

// Retail: 0x0629b750
bool EquipManager::VerifyListSync(EquipDescList const& other) const
{
    // Destroyed equipment is found as well.
    for (EquipDesc const& desc : other.GetItems())
    {
        CEquip const* equip = FindByID(desc.ID);
        if (equip == nullptr)
            return false;
        if (desc.ArchID != equip->EquipArch()->Nickname.ID)
            return false;
        double const healthDiff =
            fabs((double)desc.Health - equip->GetRelativeHealth());
        if (!(healthDiff < HEALTH_SYNC_TOLERANCE))
            return false;
    }

    EquipTraverser walk((int)ALL_EQUIP_TYPES);
    for (;;)
    {
        CEquip const* equip = Traverse(walk);
        if (equip == nullptr)
            return true;
        EquipDesc tempDesc;
        bool hasDesc = equip->GetEquipDesc(tempDesc);
        if (hasDesc && other.FindEquipmentItem(equip->GetID()) == nullptr)
            return false;
    }
}
