// The star systems, bases and zones of universe.ini and the system files.
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Exports.h"
#include "EngBase/IEngineInstance.h"

#include "FLIDMaker.h"
#include "IDTypes.h"
#include "INIReader.h"
#include "Csys.h"
#include "WeightedVector.h"
#include "FixedString.h"
#include "Archetype.h"
#include "Spatial.h"

#include <list>
#include <vector>

namespace Geometry { struct Sphere; struct Frustum; }
namespace CmnAsteroid { struct LootableZoneEntry; }

// What the player knows of an object or zone. The initial value comes from the visit key, the rest
// from what the player discovers. Some bits mean different things for a base and for a zone.
enum VisitFlag
{
    VISIT_SHOWN = 0x01,
    VISIT_EXTRA_INFO = 0x02,
    VISIT_COMMODITIES = 0x04,
    VISIT_EQUIPMENT = 0x08,
    VISIT_SHIPS = 0x10,

    VISIT_ZONE_MINING = 0x04,  // the zone is in the filter for mining zones
    VISIT_ZONE_INFO = 0x08,
    VISIT_SHORT_RANGE = 0x10,  // the object is discovered at 7000 m from its surface

    VISIT_ZONE = 0x20,
    VISIT_FACTION = 0x40,
    VISIT_UNKNOWABLE = 0x80,   // the object is never discovered
};

namespace Universe
{
    struct IZone;

    // A jump connection of a system, from an [Object] with a goto key.
    struct SystemConnection
    {
        StarSystemID GotoSystemID;
        IDString Object;
        WorldObjectID ObjectID;  // the same id as Object
        Vector Pos;             // -0.1 on each axis without a pos key
        unsigned char Visit;
        unsigned GateType;      // SolarGateType
    };

    // An [Object] of a system file. The name of the key stands behind each member.
    struct SystemObject
    {
        FixedString<64> Nickname;   // nickname
        Vector Pos;             // pos
        GameArchetypeID ArchetypeID; // archetype
        int IDsName;            // ids_name
        int IDsInfo;            // ids_info, ids_info_card, infocard_ids or a misspelt name
        FixedString<32> Reputation; // reputation
        UniverseBaseID DockWith; // dock_with
        StarSystemID GotoSystemID; // goto
        UniverseBaseID BaseID;  // base; 0 for an unknown base
        FixedString<64> NextRing;   // next_ring
        FixedString<64> PrevRing;   // prev_ring
        unsigned char Visit;    // visit; 1 with a star key
    };

    // A zone of a system with the position of the file reader at its [Zone] header.
    struct SystemZone
    {
        INIReader::State ReaderState;
        const IZone* Zone;
    };

    // A star system. The members are public because Common, Server and freelancer read many of them
    // without the functions.
    struct ISystem
    {
        virtual StarSystemID GetID() const = 0;
        // One function for both bases of CSystem.
        virtual const FixedString<64>& GetMsgIDPrefix() const = 0;
        virtual const char* GetNickname() const = 0;
        virtual int GetStridName() const = 0;
        virtual int GetIDsInfo() const = 0;
        virtual const char* GetFile() const = 0;
        // In the order of the file.
        virtual const std::list<SystemZone>* GetZones() const = 0;
        // Built at the first call.
        virtual ISpatialPartition* GetZoneTree() const = 0;
        // The properties of all zones that the sphere touches. Of the zones with a
        // ZONE_PROP_OBJECT_ZONE bit only the one with the smallest radius counts.
        virtual unsigned GetSphereProperties(const Geometry::Sphere* query) const = 0;
        // The properties of all zones that the sphere touches.
        virtual unsigned GetNestedProperties(const Geometry::Sphere* query) const = 0;
        // The zone with the smallest radius that contains point.
        virtual const IZone* GetSmallestZoneAt(const Vector* point) const = 0;
        // As GetSmallestZoneAt, for zones with drag, interference or damage.
        virtual const IZone* GetSmallestPhysicalZoneAt(const Vector* point) const = 0;
        // As GetSmallestZoneAt, for zones that have a property of mask.
        virtual const IZone* GetSmallestZoneWithPropertiesAt(const Vector* point, unsigned mask) const = 0;
        virtual int GetConnectionCount() const = 0;
        // False when index is out of range.
        virtual bool GetConnection(unsigned index, SystemConnection* out) const = 0;
        // Reads the system file again unless its objects are still loaded. All systems share one
        // list of objects.
        virtual int GetObjectCount() const = 0;
        // False when index is out of range. Not "GetObject", which <wingdi.h> defines as a macro.
        virtual bool GetSystemObject(unsigned index, SystemObject* out) const = 0;
        virtual const Vector* GetPos() const = 0;
        virtual unsigned char GetVisit() const = 0;
        virtual void SetVisit(unsigned char newVisit) = 0;
        virtual float GetNavMapScale() const = 0;
        virtual unsigned GetSpaceMusic() const = 0;          // [Music] space

        StarSystemID NicknameID = NO_SYSTEM_ID;
        CacheString Nickname{};
        CacheString File{};
        int StridName = 0;
        int IDsInfo = 0;
        unsigned char Visit = 0;
        float NavMapScale = 1.0f;
        bool HasNavMap = true;  // false: the nav map of the system stays empty
        Vector Pos{0.0f, 0.0f, 0.0f};
    };

    // A [Territory] of universe.ini: a group of systems with a name on the universe map and in the
    // player list, and a caption for the arrival in them. A string id is 0 without its key.
    struct Territory
    {
        int TerritoryStrid = 0;
        bool HasNavMapPos = false;           // false: the name is not on the map
        Vector NavMapPos{0.0f, 0.0f, 0.0f};  // in the units of ISystem::Pos
        int SystemArrivalStrid = 0;          // a format with %s for the system and %s for the name
        std::vector<StarSystemID> Systems;
    };

    // A [Base] of universe.ini. The members are public because Common, Server and freelancer read
    // many of them without the functions.
    struct IBase
    {
        virtual UniverseBaseID GetID() const = 0;
        virtual const char* GetNickname() const = 0;
        virtual int GetStridName() const = 0;
        virtual const char* GetFile() const = 0;
        virtual StarSystemID GetSystem() const = 0;
        virtual const char* GetBgcsBaseRunBy() const = 0;
        virtual GameArchetypeID GetShipSml01() const = 0;
        virtual GameArchetypeID GetShipSml02() const = 0;
        virtual GameArchetypeID GetShipSml03() const = 0;
        virtual GameArchetypeID GetShipMdm01() const = 0;
        virtual GameArchetypeID GetShipMdm02() const = 0;
        virtual GameArchetypeID GetShipMdm03() const = 0;
        virtual GameArchetypeID GetShipLrg01() const = 0;
        virtual GameArchetypeID GetShipLrg02() const = 0;
        virtual GameArchetypeID GetShipLrg03() const = 0;
        virtual GameArchetypeID GetTerrainTiny() const = 0;
        virtual GameArchetypeID GetTerrainSml() const = 0;
        virtual GameArchetypeID GetTerrainMdm() const = 0;
        virtual GameArchetypeID GetTerrainLrg() const = 0;
        virtual GameArchetypeID GetTerrainDyna01() const = 0;
        virtual GameArchetypeID GetTerrainDyna02() const = 0;
        virtual bool IsAutosaveForbidden() const = 0;
        virtual void SetSystem(StarSystemID newSystemID) = 0;
        virtual WorldObjectID GetSpaceObjectID() const = 0;
        virtual unsigned char GetSpaceObjectVisit() const = 0;
        virtual void SetSpaceObjectID(WorldObjectID newSpaceObjectID) = 0;
        virtual void SetSpaceObjectVisit(unsigned char newVisit) = 0;

        UniverseBaseID NicknameID = NO_BASE_ID;
        CacheString Nickname{};
        int StridName = 0;
        CacheString File{};
        StarSystemID SystemID = NO_SYSTEM_ID;
        std::string BgcsBaseRunBy;     // BGCS_base_run_by
        // The [Object] of the system file that has this base and the same ids_name as its
        // strid_name. 0 without one.
        WorldObjectID SpaceObjectID = NO_OBJECT_ID;
        unsigned char SpaceObjectVisit = 0;
        GameArchetypeID ShipSml[3] = {};
        GameArchetypeID ShipMdm[3] = {};
        GameArchetypeID ShipLrg[3] = {};
        GameArchetypeID TerrainTiny = NO_ARCHETYPE_ID;
        GameArchetypeID TerrainSml = NO_ARCHETYPE_ID;
        GameArchetypeID TerrainMdm = NO_ARCHETYPE_ID;
        GameArchetypeID TerrainLrg = NO_ARCHETYPE_ID;
        GameArchetypeID TerrainDyna01 = NO_ARCHETYPE_ID;
        GameArchetypeID TerrainDyna02 = NO_ARCHETYPE_ID;
        bool AutosaveForbidden = false;
    };

    // The property_flags of a zone. The keys damage, drag_modifier, interference, music and
    // spacedust set their bit. The mission condition Cnd_InZone uses the names of the masks. The
    // bits of ZONE_PROP_OBJECT_ZONE are the kinds of asteroid fields, which the nav map shows with
    // different textures. The danger is the colour of the zone's caption (NNArrivalTextShowZones).
    enum ZoneProperty : unsigned
    {
        ZONE_PROP_DANGER_LOW = 0x8,
        ZONE_PROP_DANGER_MEDIUM = 0x10,
        ZONE_PROP_DANGER_HIGH = 0x20,
        ZONE_PROP_ROCK = 0x40,
        ZONE_PROP_DEBRIS = 0x80,
        ZONE_PROP_ICE = 0x100,
        ZONE_PROP_LAVA = 0x200,
        ZONE_PROP_NOMAD_ASTEROIDS = 0x400,
        ZONE_PROP_CRYSTAL = 0x800,
        ZONE_PROP_MINES = 0x1000,
        ZONE_PROP_BADLANDS = 0x2000,
        ZONE_PROP_VOLATILE_GASES = 0x4000,
        ZONE_PROP_OBJECT_ZONE = 0x7fc0,
        ZONE_PROP_NEBULA = 0x8000,
        ZONE_PROP_EXCLUSION_ZONE = 0x30000,
        ZONE_PROP_DAMAGE = 0x40000,
        ZONE_PROP_DRAG = 0x80000,
        ZONE_PROP_INTERFERENCE = 0x100000,
        ZONE_PROP_SPACEDUST = 0x200000,
        ZONE_PROP_MUSIC = 0x400000,
    };
    // The shape key. INVALID stands for an unknown name.
    enum ZoneShape
    {
        ZONE_SHAPE_INVALID = 0,
        ZONE_SHAPE_SPHERE = 1,
        ZONE_SHAPE_ELLIPSOID = 2,
        ZONE_SHAPE_BOX = 3,
        ZONE_SHAPE_CYLINDER = 4,
        ZONE_SHAPE_RING = 5,
        ZONE_SHAPE_MESH = 6,
    };

    struct IZoneImmersion
    {
        // How deep a point is in the zone: 0 outside, 1 inside, and between them in the outer part
        // that edge_fraction gives.
        //
        // The double results are used without a rounding to float.
        virtual double GetImmersion(const Vector& point) const = 0;
    };

    constexpr int ZONE_PHYSICAL_EFFECT_NOT_CACHED = -1;
    constexpr float ZONE_RADIUS_NOT_CACHED = -1.0f;

    // A zone of a star system. The destructor is not virtual: delete it as a CZone.
    struct IZone : IZoneImmersion
    {
        virtual SpaceZoneID GetID() const = 0;
        virtual StarSystemID GetSystem() const = 0;
        virtual const Transform& GetTransform() const = 0;
        virtual const Vector& GetPos() const = 0;
        virtual const Matrix& GetOrientation() const = 0;
        virtual unsigned GetShape() const = 0;
        virtual unsigned long GetProperties() const = 0;
        virtual const Vector& GetFogColor() const = 0;          // property_fog_color
        virtual Vector GetSize() const = 0;
        virtual long GetMeshHandle() const = 0;
        virtual float GetRadius() const = 0;                    // of the bounding sphere

        // The zone grows by margin.
        virtual bool InZone(const Vector& point, float margin) const = 0;
        // As InZone, without regard to the height.
        virtual bool InZoneXZ(const Vector& point, float margin) const = 0;
        // From the surface, negative inside.
        virtual double GetDistance(const Vector& point) const = 0;
        // From the centre to the surface. direction is in world space and has the length 1.
        virtual double GetRadiusAlong(const Vector& direction) const = 0;
        // The point where the line from the centre through point leaves the zone.
        virtual Vector GetSurfacePoint(const Vector& point) const = 0;
        // The distance from the centre divided by the radius in that direction: 1 at the surface.
        virtual double ClassifyPoint(const Vector& point) const = 0;
        // The first point where the line from start to end enters the zone.
        virtual bool Intersect(const Vector& start, const Vector& end, Vector& outHit) const = 0;

        virtual float GetEdgeFraction() const = 0;
        virtual bool HasPhysicalEffect() const = 0;
        virtual float GetDragModifier() const = 0;
        virtual float GetDamage() const = 0;
        virtual float GetInterference() const = 0;
        // The number of faction lines.
        virtual int GetPopulationCount() const = 0;
        // False when index is out of range.
        virtual bool GetPopulationEntry(int index, ReputationGroupID& outID, float& outWeight) const = 0;
        virtual const WeightedVector<ReputationGroupID>& GetPopulation() const = 0;
        virtual bool HasPathLabel() const = 0;
        virtual IDString GetMusic() const = 0;
        // True when the zone has spacedust.
        virtual bool GetSpacedust(const char*& outSpacedust, int& outMaxParticles) const = 0;
        virtual CmnAsteroid::LootableZoneEntry* GetLootableInfo() const = 0;
        virtual unsigned char GetVisit() const = 0;
        virtual int GetName() const = 0;
        virtual int GetIDsInfo() const = 0;
        // Takes ownership and frees the old record.
        virtual void SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry) = 0;
        virtual void SetVisit(unsigned char newVisit) = 0;      // VISIT_ZONE is always set

    protected:
        SpaceZoneID m_NicknameID = NO_ZONE_ID;
    public:
        StarSystemID SystemID = NO_SYSTEM_ID;
    protected:
        Transform m_Transform{};
        unsigned m_Shape = ZONE_SHAPE_INVALID;                       // ZoneShape
        unsigned m_PropertyFlags = 0;
        Vector m_Size{0.0f, 0.0f, 0.0f};
        long m_MeshHandle = INVALID_ARCHETYPE_INDEX;                 // owned
        float m_EdgeFraction = 0.0f;                                 // 0 to 1
        mutable int m_PhysicalEffect = ZONE_PHYSICAL_EFFECT_NOT_CACHED;
        float m_DragModifier = 1.0f;
        float m_Damage = 0.0f;
        float m_Interference = 0.0f;
        mutable float m_CachedRadius = ZONE_RADIUS_NOT_CACHED;
        unsigned m_MusicID = 0;
        CacheString m_Spacedust{};
        int m_SpacedustMaxParticles = 0;
        Vector m_FogColor{1.0f, 1.0f, 1.0f};                         // 0 to 1 each
        CmnAsteroid::LootableZoneEntry* m_OwnedLootEntry = nullptr;  // owned
        bool m_PathLabel = false;
        // The ids are MakeID of the faction.
        WeightedVector<ReputationGroupID> m_Population;
        unsigned char m_Visit = VISIT_ZONE;
        int m_IDsName = 0;
        int m_IDsInfo = 0;
    };

    // The kind of the object with the goto key, from the type of its archetype.
    enum SolarGateType
    {
        SOLAR_GATE_NONE = 0,
        SOLAR_GATE_JUMP_GATE = 1,
        SOLAR_GATE_JUMP_HOLE = 2,
        SOLAR_GATE_AIRLOCK = 3,
    };

    COMMON_API bool __cdecl Startup(const char* relPath);

    COMMON_API void __cdecl Shutdown();

    // Game days in this time of the server clock, from [Time] seconds_per_day.
    COMMON_API double __cdecl SecondsToDays(double seconds);

    COMMON_API unsigned __cdecl NumSystems();  // retail: num_systems
    COMMON_API StarSystemID __cdecl GetSystemID(const char* nickname);  // retail: get_system_id
    COMMON_API const ISystem* __cdecl GetSystem(StarSystemID systemID);  // retail: get_system
    // Appends relPath to the folder of universe.ini. dest needs room for MAX_PATH characters.
    COMMON_API void __cdecl GetFilename(char* dest, const char* relPath);  // retail: get_filename
    COMMON_API ISystem* __cdecl GetFirstSystem();
    COMMON_API ISystem* __cdecl GetNextSystem();

    // In the order of the file.
    COMMON_API const std::vector<Territory>& __cdecl GetTerritories();
    // The territory_strid of the first [Territory] that has the system and a name, otherwise the
    // strid_name of the system; 0 for an unknown system.
    COMMON_API int __cdecl GetTerritoryOrSystemStrid(StarSystemID systemID);

    COMMON_API unsigned __cdecl NumBases();  // retail: num_bases
    COMMON_API UniverseBaseID __cdecl GetBaseID(const char* nickname);  // retail: get_base_id
    COMMON_API IBase* __cdecl GetBase(UniverseBaseID nicknameID);  // retail: get_base
    COMMON_API IBase* __cdecl GetFirstBase();
    COMMON_API IBase* __cdecl GetNextBase();

    // The names of zones are unique in all systems.
    COMMON_API const IZone* __cdecl GetZone(SpaceZoneID zoneID);  // retail: get_zone
    // retail: get_zone
    COMMON_API const IZone* __cdecl GetZone(const char* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(const char* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(SpaceZoneID zoneID);
    // The zones of a system in the order of its file.
    COMMON_API const IZone* __cdecl FirstZone(StarSystemID systemID);  // retail: first_zone
    COMMON_API const IZone* __cdecl NextZone(const IZone* current);  // retail: next_zone

    // The system that the object leads to, 0 for an object without goto.
    COMMON_API StarSystemID __cdecl GetGateSystem(WorldObjectID nicknameID);  // retail: get_gate_system
}
