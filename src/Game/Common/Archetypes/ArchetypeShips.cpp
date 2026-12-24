// The ship and solar archetypes with their collision groups and shield links.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "Common/FLIDMaker.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    // Constants local to this file.
    namespace
    {
        // A missing or unknown "type".
        constexpr unsigned DEFAULT_GROUP_TYPE = 1;

        constexpr double MAX_BANK_ANGLE_DEGREES = 180.0;
    } // namespace

    // Types and helpers local to this file.
    namespace
    {
        // The types of the "docking_sphere" key.
        const NamedValue DOCK_TYPES[] = {
            {"berth", TERM_BERTH},
            {"moor_small", TERM_MOOR_SMALL},
            {"moor_medium", TERM_MOOR_MEDIUM},
            {"moor_large", TERM_MOOR_LARGE},
            {"ring", TERM_RING},
            {"pad", TERM_RING}, // there is no type of its own
            {"jump", TERM_JUMP},
            {"airlock", TERM_AIRLOCK},
        };

        // The names of the "type" key.
        const NamedValue COLLISION_GROUP_TYPES[] = {
            {"Fin", CollisionGroup::GROUP_TYPE_FIN},
            {"Top_Fin", CollisionGroup::GROUP_TYPE_TOP_FIN},
            {"Port_Fin", CollisionGroup::GROUP_TYPE_PORT_FIN},
            {"Starboard_Fin", CollisionGroup::GROUP_TYPE_STARBOARD_FIN},
            {"Port_Wing", CollisionGroup::GROUP_TYPE_PORT_WING},
            {"Starboard_Wing", CollisionGroup::GROUP_TYPE_STARBOARD_WING},
            {"Middle_Wing", CollisionGroup::GROUP_TYPE_MIDDLE_WING},
            {"Engine", CollisionGroup::GROUP_TYPE_ENGINE},
            {"Port_Engine", CollisionGroup::GROUP_TYPE_PORT_ENGINE},
            {"Middle_Engine", CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE},
            {"Starboard_Engine", CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE},
            {"Top_Engine", CollisionGroup::GROUP_TYPE_TOP_ENGINE},
            {"Bottom_Engine", CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE},
            {"Spoiler", CollisionGroup::GROUP_TYPE_SPOILER},
            {"Tail", CollisionGroup::GROUP_TYPE_TAIL},
            {"Port_Side_Panel", CollisionGroup::GROUP_TYPE_PORT_SIDE_PANEL},
            {"Starboard_Side_Panel", CollisionGroup::GROUP_TYPE_STARBOARD_SIDE_PANEL},
            {"Port_Arm", CollisionGroup::GROUP_TYPE_PORT_ARM},
            {"Starboard_Arm", CollisionGroup::GROUP_TYPE_STARBOARD_ARM}
        };

        // The names of the "linked_equip" key.
        const NamedValue LINKED_EQUIP_TYPES[] = {
            {"scanner", EQUIP_TYPE_SCANNER},
            {"engine", EQUIP_TYPE_ENGINE},
            {"weapon", EQUIP_TYPE_GUN},
            {"shield", EQUIP_TYPE_SHIELD},
            {"thruster", EQUIP_TYPE_THRUSTER},
            {"power", EQUIP_TYPE_POWER},
            {"light", EQUIP_TYPE_LIGHT},
            {"tractor", EQUIP_TYPE_TRACTOR},
            {"attached_fx", EQUIP_TYPE_ATTACHED_FX},
            {"internal_fx", EQUIP_TYPE_INTERNAL_FX},
            {"tradelane", EQUIP_TYPE_TRADE_LANE},
            {"repairdroid", EQUIP_TYPE_REPAIR_DROID},
            {"cloaking_device", EQUIP_TYPE_CLOAK},
            {"armor", EQUIP_TYPE_ARMOR}
        };

        // True if the hardpoint or the archetype is missing.
        bool DamageObjUnmatched(const DamageObjInfo& info)
        {
            if (info.Hardpoint.Value[0] == '\0')
                return true;
            if (!IsSetID(info.Arch.ID))
                return true;
            return false;
        }

        // The two keys of a pair can come in any order: they fill the last entry if it lacks this
        // half, otherwise they start a new one.
        void FillOrPushHP(std::vector<DamageObjInfo>& list, const char* hp)
        {
            if (!list.empty() && list.back().Hardpoint.Value[0] == '\0')
            {
                list.back().Hardpoint.Value = hp;
                return;
            }
            DamageObjInfo info;
            info.Hardpoint.Value = hp;
            list.push_back(info);
        }

        void FillOrPushObj(std::vector<DamageObjInfo>& list, unsigned archID)
        {
            if (!list.empty() && list.back().Arch.IsEmpty())
            {
                list.back().Arch.ID = archID;
                return;
            }
            DamageObjInfo info;
            info.Arch.ID = archID;
            list.push_back(info);
        }

        // Retail: 0x062f9700
        bool ReadDamagePair(INIReader& reader, CollisionGroup* group)
        {
            if (reader.IsValue("dmg_hp"))
            {
                FillOrPushHP(group->DmgObjs.Items, StringAlloc(reader.GetValueString(), false));
                return true;
            }
            if (reader.IsValue("dmg_obj"))
            {
                FillOrPushObj(group->DmgObjs.Items, CreateID(reader.GetValueString()));
                return true;
            }
            if (reader.IsValue("group_dmg_hp"))
            {
                FillOrPushHP(group->GroupDmgObjs.Items, StringAlloc(reader.GetValueString(), false));
                return true;
            }
            if (reader.IsValue("group_dmg_obj"))
            {
                FillOrPushObj(group->GroupDmgObjs.Items, CreateID(reader.GetValueString()));
                return true;
            }
            return false;
        }

        // One incomplete pair drops the whole list.
        void DropUnmatchedDamage(const CollisionGroup* group, DamageObjInfoList& list,
                                 const char* fmt, int line)
        {
            if (list.IsValid())
                return;
            g_Fdump(FDUMP_WARNING, fmt, __FILE__, line, group->ObjName.Value);
            list.Items.clear();
        }
    } // namespace

    // Retail: 0x0626f8a0
    DamageObjInfo::DamageObjInfo()
    {
        Hardpoint.Clear();
        Arch.Clear();
    }

    // Retail: 0x0626c6c0
    ShieldLink::ShieldLink()
    {
        ShieldArch.Clear();
        EquipID = SUBOBJ_ID_NONE;
        Hardpoint.Clear();
    }

    // Retail: 0x0626f840
    bool DamageObjInfo::operator<(const DamageObjInfo& other) const
    {
        return Arch.ID < other.Arch.ID;
    }

    // Retail: 0x0626f820
    bool DamageObjInfo::operator==(const DamageObjInfo& other) const
    {
        return Arch.ID == other.Arch.ID;
    }

    // Retail: 0x0626f860
    bool DamageObjInfo::operator!=(const DamageObjInfo& other) const
    {
        return Arch.ID != other.Arch.ID;
    }

    // Retail: 0x0626f880
    bool DamageObjInfo::operator>(const DamageObjInfo& other) const
    {
        return other.Arch.ID < Arch.ID;
    }

    // Retail: 0x0626f8c0
    bool DamageObjInfoList::IsValid() const
    {
        for (const DamageObjInfo& info : Items)
        {
            if (DamageObjUnmatched(info))
                return false;
        }
        return true;
    }

    // Retail: 0x062f9930
    CollisionGroup::CollisionGroup()
        : Next(nullptr)
        , ID(SUBOBJ_ID_NONE)
        , Type(DEFAULT_GROUP_TYPE)
        , HitPts(0)
        , Separable(false)
        , DestroyParent(false)
        , RootHealthProxy(false)
        , ParentImpulse(0.0f)
        , ChildImpulse(0.0f)
        , Mass(1.0f)
        , RotationInertiaSet(false)
        , RotationInertiaX(0.0f)
        , RotationInertiaY(0.0f)
        , RotationInertiaZ(0.0f)
        , ExplosionResistance(1.0f)
        , LinkedEquipType(0)
        , LinkedEquipHealth(0.0f)
    {
        ObjName.Clear();
        SeparationExplosion.Clear();
        DebrisType.Clear();
    }

    // Retail: 0x062f9b10
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID)
    {
        CollisionGroup* group = new CollisionGroup();
        group->ID = groupID;

        while (reader.ReadValue())
        {
            if (reader.IsValue("obj"))
            {
                group->ObjName.Value = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("type"))
            {
                const NamedValue* const type = FindNamedValue(COLLISION_GROUP_TYPES, reader.GetValueString());
                group->Type = type != nullptr ? type->Value : DEFAULT_GROUP_TYPE;
            }
            else if (reader.IsValue("hit_pts"))
            {
                group->HitPts = reader.GetValueInt(0);
            }
            else if (reader.IsValue("separable"))
            {
                group->Separable = true;
            }
            else if (reader.IsValue("destroy_parent"))
            {
                if (reader.IsValueEmpty(0))
                    group->DestroyParent = true;
                else
                    group->DestroyParent = reader.GetValueBool(0);
            }
            else if (reader.IsValue("root_health_proxy"))
            {
                group->RootHealthProxy = reader.GetValueBool(0);
            }
            else if (reader.IsValue("parent_impulse"))
            {
                group->ParentImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("child_impulse"))
            {
                group->ChildImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("mass"))
            {
                group->Mass = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("rotation_inertia"))
            {
                if (ReadRotationInertia(reader, owner->Nickname.GetLogString(), group->RotationInertiaX,
                                        group->RotationInertiaY, group->RotationInertiaZ))
                    group->RotationInertiaSet = true;
            }
            else if (reader.IsValue("separation_explosion"))
            {
                group->SeparationExplosion.ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("debris_type"))
            {
                group->DebrisType.ID = CreateID(reader.GetValueString());
            }
            else if (ReadDamagePair(reader, group))
            {
            }
            else if (reader.IsValue("explosion_resistance"))
            {
                group->ExplosionResistance = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("fuse"))
            {
                GroupFuse fuse;
                fuse.Fuse.ID = CreateID(reader.GetValueString(0));
                fuse.StartOffset = reader.GetValueFloat(1);
                fuse.HitPointThreshold = reader.GetValueFloat(2);
                group->Fuses.push_back(fuse);
            }
            else if (reader.IsValue("linked_equip"))
            {
                const NamedValue* const type = FindNamedValue(LINKED_EQUIP_TYPES, reader.GetValueString(0));
                group->LinkedEquipType = type != nullptr ? type->Value : EQUIP_TYPE_NONE;
                group->LinkedEquipHealth = reader.GetValueFloat(1);
            }
        }

        DropUnmatchedDamage(group, group->DmgObjs,
                            "%s(%d) : *** WARNING: Unmatched dmg_obj or dmg_hp values for Group[%s].  No damage objects will be attached.",
                            __LINE__);
        DropUnmatchedDamage(group, group->GroupDmgObjs,
                            "%s(%d) : *** WARNING: Unmatched group_dmg_obj or group_dmg_hp values for Group[%s].  No damage objects will be attached.",
                            __LINE__);

        if (owner->CollisionGroups == nullptr)
        {
            owner->CollisionGroups = group;
            return;
        }
        CollisionGroup* tail = owner->CollisionGroups;
        while (tail->Next != nullptr)
            tail = tail->Next;
        tail->Next = group;
    }

    CEqObjArchetype::CEqObjArchetype(ICliObj* companion)
        : CRootArchetype(companion)
        , CollisionGroups(nullptr)
        , ShieldIDNext(SubObjectID::SHIELD_ID_BASE)
        , Nomad(false)
        , DockingCamera(true)
    {
    }

    // Retail: 0x062f1460
    CEqObjArchetype::CEqObjArchetype(const CEqObjArchetype& other)
        : CRootArchetype(nullptr)
        , CollisionGroups(nullptr)
        , ShieldIDNext(SubObjectID::SHIELD_ID_BASE)
        , Nomad(false)
        , DockingCamera(true)
    {
        operator=(other);
    }

    CEqObjArchetype::~CEqObjArchetype()
    {
        CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            CollisionGroup* next = group->Next;
            delete group;
            group = next;
        }
    }

    // Does not free the collision groups that this archetype had.
    const CEqObjArchetype& CEqObjArchetype::operator=(const CEqObjArchetype& other)
    {
        CRootArchetype::operator=(other);

        DockingSpheres = other.DockingSpheres;

        const CollisionGroup* srcHead = other.CollisionGroups;
        CollisionGroup* newHead = nullptr;
        CollisionGroup** tail = &newHead;
        for (const CollisionGroup* cur = srcHead; cur != nullptr; cur = cur->Next)
        {
            CollisionGroup* newNode = new CollisionGroup(*cur);
            newNode->Next = nullptr;
            *tail = newNode;
            tail = &newNode->Next;
        }
        CollisionGroups = newHead;

        return *this;
    }

    // Retail: 0x062f1c60
    void CEqObjArchetype::Redefine(const CRootArchetype& other)
    {
        CRootArchetype::Redefine(other);
    }

    bool CEqObjArchetype::Read(INIReader& reader)
    {
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("docking_camera"))
        {
            DockingCamera = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("docking_sphere"))
        {
            DockingSphere sphere;

            const NamedValue* const type = FindNamedValue(DOCK_TYPES, reader.GetValueString(0));
            sphere.Type = type != nullptr ? type->Value : TERM_NONE;

            char* hardpointAlloc = StringAlloc(reader.GetValueString(1), false);
            _strlwr(hardpointAlloc);
            sphere.HardpointName = hardpointAlloc;

            sphere.Radius = reader.GetValueFloat(2);

            if (!reader.IsValueEmpty(3))
                sphere.AnimName = StringAlloc(reader.GetValueString(3), false);

            DockingSpheres.push_back(sphere);
            return true;
        }

        if (reader.IsValue("fuse"))
        {
            GroupFuse fuse;
            fuse.Fuse.ID = CreateID(reader.GetValueString(0));
            fuse.StartOffset = reader.GetValueFloat(1);
            fuse.HitPointThreshold = reader.GetValueFloat(2);
            Fuses.push_back(fuse);
            return true;
        }

        if (reader.IsValue("shield_link"))
        {
            ShieldLink link;
            const char* archName = reader.GetValueString(0);
            link.ShieldArch.ID = CreateID(archName);
            ++ShieldIDNext;
            link.EquipID = ShieldIDNext;
            link.Hardpoint.Value = StringAlloc(reader.GetValueString(1), false);
            unsigned valueIndex = 2;
            while (!reader.IsValueEmpty(valueIndex))
            {
                CacheString hpName;
                hpName.Value = StringAlloc(reader.GetValueString(valueIndex), false);
                link.GeneratorHps.push_back(hpName);
                valueIndex += 1;
            }
            ShieldLinks.push_back(link);
            return true;
        }

        if (reader.IsValue("nomad"))
        {
            Nomad = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    // Retail: 0x063624b0
    AClassType CEqObjArchetype::GetClassType() const
    {
        return A_CLASS_EQ_OBJ;
    }

    const CollisionGroup* CEqObjArchetype::GetGroupByID(unsigned short groupID) const
    {
        const CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            if (group->ID == groupID)
                return group;
            group = group->Next;
        }
        return nullptr;
    }

    const CollisionGroup* CEqObjArchetype::GetGroupByName(const CacheString& name) const
    {
        const CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            // The StringCache has each string only once, so the pointers are compared.
            if (group->ObjName.Value == name.Value)
                return group;
            group = group->Next;
        }
        return nullptr;
    }

    // Start with a null cursor. It is null again after the last group.
    bool CEqObjArchetype::TraverseGroups(const CollisionGroup*& cursor) const
    {
        if (cursor == nullptr)
        {
            cursor = CollisionGroups;
            return cursor != nullptr;
        }
        cursor = cursor->Next;
        return cursor != nullptr;
    }

    // Retail: 0x062f1f00
    bool CEqObjArchetype::GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const
    {
        outDescs.clear();
        for (const CollisionGroup* group = CollisionGroups; group != nullptr; group = group->Next)
        {
            CollisionGroupDesc desc;
            desc.ID = group->ID;
            desc.Pad02 = 0;
            desc.Health = 1.0f;
            outDescs.push_back(desc);
        }
        return true;
    }

    // Retail: 0x0626c950
    bool CEqObjArchetype::DockTerminalValid(int index) const
    {
        return index >= 0 && (size_t)index < DockingSpheres.size();
    }

    CSolarArchetype::CSolarArchetype(ICliObj* companion)
        : CEqObjArchetype(companion)
        , Destructible(false)
        , SolarRadius(500.0f)
        , Toughness(0)
    {
        OpenAnim.Clear();
        JumpOutHP.Clear();
        Loadout.Clear();
    }

    // Retail: 0x0626d230
    CSolarArchetype::~CSolarArchetype()
    {
    }

    // Retail: 0x062f3470
    bool CSolarArchetype::Read(INIReader& reader)
    {
        if (CEqObjArchetype::Read(reader))
            return true;

        if (reader.IsValue("toughness"))
        {
            Toughness = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("destructible"))
        {
            Destructible = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("open_anim"))
        {
            OpenAnim.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("loadout"))
        {
            Loadout.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("jump_out_hp"))
        {
            JumpOutHP.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("solar_radius"))
        {
            SolarRadius = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Of the solar's own values only Toughness changes.
    void CSolarArchetype::Redefine(const CRootArchetype& other)
    {
        CRootArchetype::Redefine(other);
        const CSolarArchetype* donor = static_cast<const CSolarArchetype*>(&other);
        Toughness = donor->Toughness;
    }

    // Retail: 0x062d1740
    AClassType CSolarArchetype::GetClassType() const
    {
        return A_CLASS_SOLAR;
    }

    const int CShipArchetype::MAX_EXHAUST_NOZZLES = 9;

    // Helpers local to this file.
    namespace
    {
        // Adds the type to the ship's hardpoint of this name, which is created if missing.
        // StringAlloc keeps one string for each name, so the pointers are compared.
        void AddHardpointType(std::vector<ShipHardpoint>& hardpoints, const CacheString& name, unsigned typeID)
        {
            for (ShipHardpoint& hardpoint : hardpoints)
            {
                if (hardpoint.Name.Value == name.Value)
                {
                    hardpoint.TypeIDs.insert(typeID);
                    return;
                }
            }

            ShipHardpoint hardpoint;
            hardpoint.Name = name;
            hardpoint.TypeIDs.insert(typeID);
            hardpoints.push_back(hardpoint);
        }
    } // namespace

    CShipArchetype::CShipArchetype(ICliObj* companion)
        : CEqObjArchetype(companion)
        , CCommReferrable()
        , IDsInfo1(0)
        , IDsInfo2(0)
        , IDsInfo3(0)
        , shipClassIDS(0)
        , NumExhaustNozzles(MAX_EXHAUST_NOZZLES)
        , HoldSize(0.0f)
        , LinearDrag(100.0f)
        , AngularDragX(0.75f)
        , AngularDragY(0.75f)
        , AngularDragZ(0.75f)
        , SteeringTorqueX(2000.0f)
        , SteeringTorqueY(2000.0f)
        , SteeringTorqueZ(2000.0f)
        , NudgeForce(0.0f)
        , StrafeForce(0.0f)
        , StrafePowerUsage(0.0f)
        , MaxBankAngle(0.0f)
        , LegalHps()
        , NanobotLimit(CARGO_LIMIT_UNLIMITED)
        , ShieldBatteryLimit(CARGO_LIMIT_UNLIMITED)
    {
        BayDoorAnim.Clear();
        HPBaySurface.Clear();
        HPBayExternal.Clear();
        HPTractorSource.Value = StringAlloc("HpHeadlight", false);
    }

    // Retail: 0x0626d000
    CShipArchetype::~CShipArchetype()
    {
    }

    // Retail: 0x062f21b0
    bool CShipArchetype::Read(INIReader& reader)
    {
        if (CEqObjArchetype::Read(reader))
            return true;

        if (reader.IsValue("bay_door_anim"))
        {
            BayDoorAnim.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_surface"))
        {
            HPBaySurface.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_external"))
        {
            HPBayExternal.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_tractor_source"))
        {
            HPTractorSource.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("num_exhaust_nozzles"))
        {
            NumExhaustNozzles = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("hold_size"))
        {
            HoldSize = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("angular_drag"))
        {
            AngularDragX = reader.GetValueFloat(0);
            AngularDragY = reader.GetValueFloat(1);
            AngularDragZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("steering_torque"))
        {
            SteeringTorqueX = reader.GetValueFloat(0);
            SteeringTorqueY = reader.GetValueFloat(1);
            SteeringTorqueZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("nudge_force"))
        {
            NudgeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_force"))
        {
            StrafeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_power_usage"))
        {
            StrafePowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("ids_info1"))
        {
            IDsInfo1 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info2"))
        {
            IDsInfo2 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info3"))
        {
            IDsInfo3 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ship_class_ids"))
        {
            shipClassIDS = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("nanobot_limit"))
        {
            NanobotLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("shield_battery_limit"))
        {
            ShieldBatteryLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("max_bank_angle"))
        {
            // Rounded to float once, at the end.
            double degrees = reader.ValueNum(0);
            if (degrees > MAX_BANK_ANGLE_DEGREES)
                degrees = MAX_BANK_ANGLE_DEGREES;
            MaxBankAngle = (float)(degrees * (double)DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (ReadCommINIData(reader))
            return true;

        if (!reader.IsValue("hp_type"))
            return false;

        const unsigned typeID = CreateID(reader.GetValueString(0));
        for (int index = 1; !reader.IsValueEmpty(index); ++index)
        {
            CacheString hp;
            hp.Value = StringAlloc(reader.GetValueString(index), false);
            AddHardpointType(Hardpoints, hp, typeID);
        }

        // LegalHps gets only the types of the built-in table.
        unsigned value = 0;
        if (!TryLookupHPType(reader.GetValueString(0), &value) || value == HP_TYPE_NONE)
            return true;
        const HPAttachmentType type = (HPAttachmentType)value;

        LegalHps.push_back(LegalHPTypes());
        LegalHPTypes& entry = LegalHps.back();
        entry.Type = type;

        for (int index = 1; !reader.IsValueEmpty(index); ++index)
        {
            CacheString hp;
            hp.Value = StringAlloc(reader.GetValueString(index), false);
            entry.Hardpoints.push_back(hp);
        }
        return true;
    }

    // An empty list is not null: the server's equipment check needs the difference.
    // Retail: 0x062f29a0
    const std::vector<CacheString>* CShipArchetype::GetLegalHps(HPAttachmentType type) const
    {
        for (const LegalHPTypes& legal : LegalHps)
        {
            if (legal.Type == type)
                return &legal.Hardpoints;
        }
        return nullptr;
    }

    const ShipHardpoint* CShipArchetype::FindHardpoint(const char* name) const
    {
        for (const ShipHardpoint& hardpoint : Hardpoints)
        {
            if (CallDacomStricmp(hardpoint.Name.Value, name) == 0)
                return &hardpoint;
        }
        return nullptr;
    }

    bool CShipArchetype::CanMount(const CEquipmentArchetype& equipment, const char* hardpoint) const
    {
        if (equipment.HPType.IsEmpty() || equipment.GetClassType() == A_CLASS_MUNITION)
            return false;
        const ShipHardpoint* found = FindHardpoint(hardpoint);
        return found != nullptr && found->TypeIDs.count(equipment.HPType.ID) != 0;
    }

    // The other values stay.
    // Retail: 0x062f27f0
    void CShipArchetype::Redefine(const CRootArchetype& other)
    {
        CRootArchetype::Redefine(other);
        const CShipArchetype* donor = static_cast<const CShipArchetype*>(&other);
        HPBaySurface.Value = donor->HPBaySurface.Value;
        HPBayExternal.Value = donor->HPBayExternal.Value;
        HPTractorSource.Value = donor->HPTractorSource.Value;
        HoldSize = donor->HoldSize;
        LinearDrag = donor->LinearDrag;
        AngularDragX = donor->AngularDragX;
        AngularDragY = donor->AngularDragY;
        AngularDragZ = donor->AngularDragZ;
        SteeringTorqueX = donor->SteeringTorqueX;
        SteeringTorqueY = donor->SteeringTorqueY;
        SteeringTorqueZ = donor->SteeringTorqueZ;
        NudgeForce = donor->NudgeForce;
        StrafeForce = donor->StrafeForce;
        MaxBankAngle = donor->MaxBankAngle;
    }

    // Retail: 0x0626c9a0
    AClassType CShipArchetype::GetClassType() const
    {
        return A_CLASS_SHIP;
    }
}

// For the other modules, see Archetype.h.
template class COMMON_API std::list<CollisionGroupDesc>;
