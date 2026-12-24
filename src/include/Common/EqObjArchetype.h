// The archetypes of the objects that carry equipment: ships and solars.
//
// Retail: Common.dll, classes Archetype::EqObj, Archetype::Solar and Archetype::Ship.

#pragma once

#include "Common/Archetype.h"
#include "Common/PubTypes.h"
#include "Common/Watchable.h"

#include <set>
#include <vector>

namespace Archetype
{
    // A docking ring launches from its second docking sphere.
    constexpr int DOCKING_RING_LAUNCH_PORT = 1;

    // An object that carries equipment.
    struct COMMON_API CEqObjArchetype : public CRootArchetype  // retail: EqObj
    {
    public:
        explicit CEqObjArchetype(ICliObj* companion = nullptr);
        CEqObjArchetype(const CEqObjArchetype& other);
        virtual ~CEqObjArchetype();

        // For the "inherit" key of a new archetype. It does not copy ShieldIDNext, ShieldLinks,
        // Fuses, Nomad and DockingCamera.
        const CEqObjArchetype& operator=(const CEqObjArchetype& other);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // retail: get_group_by_id
        const CollisionGroup* GetGroupByID(unsigned short groupID) const;
        // retail: get_group_by_name
        const CollisionGroup* GetGroupByName(const CacheString& name) const;
        bool TraverseGroups(const CollisionGroup*& cursor) const;  // retail: traverse_groups
        bool DockTerminalValid(int index) const;  // retail: dock_terminal_valid
        // All collision groups with a health of 1.
        // retail: get_undamaged_collision_group_list
        bool GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const;

        CollisionGroup* CollisionGroups;
        unsigned short ShieldIDNext;              // the last shield id
        std::vector<ShieldLink> ShieldLinks;
        std::vector<GroupFuse> Fuses;
        bool Nomad;
        bool DockingCamera;
        struct DockingSphere
        {
            // One "docking_sphere" line: type, hardpoint, radius and, optional, the dock animation.
            // Type is a TerminalType. HardpointName is in lower case.
            float Radius = 0.0f;
            std::string HardpointName;
            std::string AnimName;
            unsigned Type = TERM_NONE;
        };
        std::vector<DockingSphere> DockingSpheres;
    };

    // A solar.
    struct COMMON_API CSolarArchetype : public CEqObjArchetype  // retail: Solar
    {
    public:
        explicit CSolarArchetype(ICliObj* companion = nullptr);
        virtual ~CSolarArchetype();

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool Destructible;
        float SolarRadius;
        int Toughness;
        CacheString OpenAnim;
        CacheString JumpOutHP;
        IDString Loadout;
    };

    // One "hp_type" line: a hardpoint type and the hardpoints that take it.
    struct LegalHPTypes
    {
        LegalHPTypes() : Type(HP_TYPE_NONE) {}

        HPAttachmentType Type;
        std::vector<CacheString> Hardpoints;
    };

    // A hardpoint in the "hp_type" lines of a ship, with the types it takes. Not in the original.
    struct ShipHardpoint
    {
        CacheString Name;
        std::set<unsigned> TypeIDs;  // names of HardpointTypeFind
    };

    // NanobotLimit and ShieldBatteryLimit of a ship without these keys.
    constexpr int CARGO_LIMIT_UNLIMITED = -1;

    // A ship.
    // retail: Ship
    struct COMMON_API CShipArchetype : public CEqObjArchetype, public CCommReferrable
    {
    public:
        explicit CShipArchetype(ICliObj* companion = nullptr);
        virtual ~CShipArchetype();

        // 9.
        static const int MAX_EXHAUST_NOZZLES;

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Null if no "hp_type" line of the ship names type.
        // retail: get_legal_hps
        const std::vector<CacheString>* GetLegalHps(HPAttachmentType type) const;

        // The entry of Hardpoints with this name, which ignores case. Null if no hp_type line names
        // the hardpoint. Not in the original, like the next one.
        const ShipHardpoint* FindHardpoint(const char* name) const;
        // Whether the hardpoint takes the hp_type of the item. False for an item without hp_type and
        // for munitions, whose hp_type only tells torpedoes.
        bool CanMount(const CEquipmentArchetype& equipment, const char* hardpoint) const;

        CacheString BayDoorAnim;
        CacheString HPBaySurface;
        CacheString HPBayExternal;
        CacheString HPTractorSource;
        int IDsInfo1;
        int IDsInfo2;
        int IDsInfo3;
        int shipClassIDS;  // ship_class_ids, the string id of the class name, 0 for none
        int NumExhaustNozzles;
        float HoldSize;
        float LinearDrag;
        float AngularDragX;
        float AngularDragY;
        float AngularDragZ;
        float SteeringTorqueX;
        float SteeringTorqueY;
        float SteeringTorqueZ;
        float NudgeForce;
        float StrafeForce;
        float StrafePowerUsage;
        float MaxBankAngle;                     // radians

        std::vector<LegalHPTypes> LegalHps;
        // The same lines by hardpoint, in file order. Also has the types that are missing in the
        // built-in table and so in LegalHps. Not in the original.
        std::vector<ShipHardpoint> Hardpoints;
        int NanobotLimit;
        int ShieldBatteryLimit;
    };
}
