// The asteroid fields: a grid of cubes that appear and disappear around the ships.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#pragma once

#include "Exports.h"
#include "Object.h"
#include "Common/AsteroidArchetype.h"
#include "ExclusionZoneMgr.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct IObjDB;
struct IObjRW;

namespace CmnAsteroid
{
    // FlushChanges sets a cube to UNKNOWN. It becomes NEAR when a ship is close again, or FAR after
    // some seconds; a FAR cube is deleted by the next FlushChanges. A new cube is ACTIVE.
    enum CubeState
    {
        CUBE_STATE_UNKNOWN = 0,
        CUBE_STATE_ACTIVE = 1,
        CUBE_STATE_NEAR = 2,
        CUBE_STATE_FAR = 3,
    };

    // The four angles that a cube can have around each axis, in radians.
    struct AxisRotations
    {
        float Angles[3][4];
    };

    // The value of the key "cube_size" of [Field], in metres. A value below 1 leaves outCubeSize as
    // it is.
    COMMON_API void __cdecl ReadCubeSize(INIReader& reader, int& outCubeSize);

    // The coordinate of the nearest cube.
    // retail: closest_cube_coord
    COMMON_API int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize);

    // Bits 21 and up are x, bits 10 to 20 z and bits 0 to 9 y, in steps of 128, each with a sign
    // bit. Client and server must get the same id for a cube. NO_CUBE_ID outside the range.
    COMMON_API unsigned long __cdecl ComputeCubeID(const Vector& pos);  // retail: compute_cube_id

    constexpr unsigned long NO_CUBE_ID = 0;

    // The orientation of a cube: turned by one of the four angles around each axis. The seed alone
    // decides about the result, so client and server get the same asteroids. False and the identity
    // if the cube is empty; freq is the probability for this, a negative one means never.
    // retail: compute_cube_orientation
    COMMON_API bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* outOrient,
                                                   const AxisRotations& rot, float freq);

    // Turns orient about the x, y and z axis, in radians.
    void TurnAboutAxes(Matrix& orient, double angleX, double angleY, double angleZ);

    // A [LootableZone] section. The dynamic_loot_ keys fill the Dynamic fields. The asteroid_loot_
    // keys have no effect.
    struct LootableZoneEntry
    {
        IDString AsteroidLootContainerID{};
        IDString DynamicLootContainerID{};
        IDString AsteroidLootCommodityID{};
        IDString DynamicLootCommodityID{};
        int AsteroidLootCountMin = 1;
        int AsteroidLootCountMax = 1;
        int DynamicLootCountMin = 1;        // 1 or more
        int DynamicLootCountMax = 1;        // 1 or more
        int AsteroidLootDifficulty = 100;
        int DynamicLootDifficulty = 1;      // 1 to 100
    };

    class AsteroidField;

    // An "asteroid" line of [Cube]: one asteroid in each cube.
    //
    // The entry owns one reference to the archetype and releases it.
    struct AsteroidCubeArchEntry
    {
        AsteroidCubeArchEntry()
            : Arch(nullptr)
            , Extent{0.0f, 0.0f, 0.0f}
            , Mine(false)
            , InstantKill(false)
        {
            MatrixSetIdentity(Orient);
        }

        AsteroidCubeArchEntry(const AsteroidCubeArchEntry&) = delete;
        AsteroidCubeArchEntry& operator=(const AsteroidCubeArchEntry&) = delete;

        ~AsteroidCubeArchEntry()
        {
            if (Arch != nullptr)
                Arch->Release();
        }

        Archetype::CAsteroidArchetype* Arch;
        // From the centre of the cube, already in metres.
        Vector Extent;
        // Relative to the cube.
        Matrix Orient;
        bool Mine;
        bool InstantKill;
    };

    // The asteroids of a cube.
    struct AsteroidCubeArch
    {
        std::list<AsteroidCubeArchEntry> ArchList;
        // In metres.
        int ArchCubeSize = 0;
    };

    // An asteroid of a changed cube.
    struct AsteroidMarker  // retail: asteroid_marker
    {
        AsteroidMarker()
            : CubeID(NO_CUBE_ID)
            , AsteroidID(0)
            , ObjID(NO_OBJECT_ID)
            , CubeActive(false)
            , Mine(false)
            , InstantKill(false)
        {
        }

        unsigned long CubeID;
        unsigned long AsteroidID;
        WorldObjectID ObjID;
        bool CubeActive;           // the cube is new
        bool Mine;
        bool InstantKill;
    };

    // A cube of a field. It owns its asteroids.
    class COMMON_API AsteroidCube  // retail: CAsteroidCube
    {
    public:
        explicit AsteroidCube(AsteroidField* ownerField);
        ~AsteroidCube();

        Vector GetPos() const;  // retail: get_pos
        Matrix GetOrient() const;  // retail: get_orient
        unsigned long GetID();  // retail: get_id
        CubeState GetState() const;  // retail: get_state
        void SetSize(int sizeValue);  // retail: set_size
        void SetSystem(StarSystemID systemID);  // retail: set_system
        void SetState(CubeState state);  // retail: set_state

        // Creates the asteroids. A cube that the seed makes empty has none.
        // retail: init
        void Init(const Vector& pos, unsigned long cubeIDValue, const AsteroidCubeArch* cubeArch, const AxisRotations& rot, float freq);

        // Adds a marker per asteroid, if the cube is new or far.
        void AppendChanges(std::vector<AsteroidMarker>& changes) const;  // retail: get_changes

        unsigned long CubeID;
        AsteroidField* Owner;
        Matrix Orient;
        Vector Pos;
        int Size;
        CubeState State;
        // Seconds in CUBE_STATE_UNKNOWN.
        float StateTimer;
        StarSystemID SystemID;
        std::list<CObject*> Asteroids;
        // The seed has made the cube empty.
        bool Empty;

    private:
        // Bits 0 to 9 for each axis, in steps of 2 m. False if pos is too far from the centre.
        // retail: compute_asteroid_id
        bool ComputeAsteroidID(const Vector& pos, unsigned long& outID);
    };

    // A field of asteroids in a zone. The cubes are created around the ships.
    class COMMON_API AsteroidField : public AsteroidCubeArch  // retail: CAsteroidField
    {
    public:
        AsteroidField();
        ~AsteroidField();

        AsteroidField(const AsteroidField&) = delete;
        AsteroidField& operator=(const AsteroidField&) = delete;

        // Reads [Cube], [Exclusion Zones] and [LootableZone].
        void Load(INIReader& reader, int cubeSize);  // retail: load

    private:
        friend class AsteroidSystem;
        void Update(float dt);  // retail: update

    public:

        // Without a zone these give 1, true and 1.
        // 0 to 1.
        float GetImmersion(const Vector& pos) const;  // retail: get_immersion
        // True if new cubes at pos can be visible.
        bool NearField(const Vector& pos);  // retail: near_field
        // 1 at the surface of the zone, 0 at dist metres from it. A dist of 0 or less gives the
        // default distance.
        float NearFieldFraction(const Vector& pos, float dist);  // retail: near_field_fraction

        // The id of the cube at pos.
        unsigned long CreateCubeID(const Vector& pos);  // retail: create_cube_id

        // The centre of the cube at pos.
        Vector ClosestCubePos(const Vector& pos);  // retail: closest_cube_pos

        AsteroidCube* FindCube(unsigned long cubeID);  // retail: find_cube

        // Creates the cubes next to pos and one ahead. dir is the direction of the flight.
        void PopulateAsteroids(const Vector& pos, const Vector& dir);  // retail: populate_asteroids

        // Deletes the FAR cubes and the markers. The other cubes become UNKNOWN.
        void FlushChanges();  // retail: flush_changes
        // The markers of all changed cubes. The field owns them until FlushChanges.
        const std::vector<AsteroidMarker>& GetChanges();  // retail: get_changes

        int GetCubeSize() const;  // retail: get_cube_size
        void SetCubeSize(int size);  // retail: set_cube_size
        void SetSystem(StarSystemID systemIDValue);  // retail: set_system
        AxisRotations& GetAxisRotations();  // retail: get_axis_rotations
        Exclusion::CAsteroidExclusionZoneMgr* GetExclusionMgr() const;  // retail: get_exclusion_mgr
        // The first lootable zone at pos, else the zone of the field if it is lootable, else null.
        // retail: get_lootable_zone
        const Universe::IZone* GetLootableZone(const Vector& pos) const;
        void SetFillDist(int dist);  // retail: set_fill_dist
        void SetEmptyFreq(float freq);  // retail: set_empty_freq

        void SetZone(const Universe::IZone* zone);    // retail: set_zone

        int AddRef();
        int Release();

    private:
        int m_RefCount;
        std::map<unsigned long, AsteroidCube> m_Cubes;
        // Null until SetZone.
        Universe::IZone* m_Zone;
        // Owned.
        std::vector<AsteroidMarker> m_Changes;
        // Owned.
        Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
        StarSystemID m_SystemID;
        AxisRotations m_Rotations;
        // In metres.
        int m_CubeSize;
        // In metres.
        int m_FillDist;
        // The probability that a cube is empty.
        float m_EmptyFreq;
        std::list<Universe::IZone*> m_LootZones;

    public:
        const AxisRotations& GetRotations() const { return m_Rotations; }

    private:
        // Creates the cube at candidate if it is closer to pos than the threshold.
        // retail: populate_asteroids_internal
        void PopulateAsteroidsInternal(const Vector& pos, const Vector& candidate, float distSqThreshold);
    };

    // The fields of one star system. It owns a reference to each.
    class COMMON_API AsteroidSystem  // retail: CAsteroidSystem
    {
    public:
        AsteroidSystem();
        ~AsteroidSystem();

        // The system keeps the only reference.
        AsteroidField* CreateField();  // retail: create_field
        // Moves the fields along with all ships of objDB that are not in a trade lane. A ship is in
        // two fields at most.
        void Update(IObjDB* objDB, float dt);  // retail: update

        int AddRef();
        int Release();

        // No new references. Both use one cursor.
        AsteroidField* FindFirst();
        AsteroidField* FindNext();

        StarSystemID GetSysID() const { return SystemID; }  // retail: get_sys_id
        void SetSysID(StarSystemID sysID) { SystemID = sysID; }  // retail: set_sys_id

        int RefCount;
        StarSystemID SystemID;
        std::list<AsteroidField*> Fields;
        std::list<AsteroidField*>::iterator FindIter;
    };

    // The results of Load and Unload.
    enum AsteroidSystemRefResult
    {
        ASTEROID_SYSTEM_UNKNOWN = 0,
        ASTEROID_SYSTEM_ONLY_REFERENCE = 1,
        ASTEROID_SYSTEM_SHARED = 2,
    };

    COMMON_API AsteroidSystemRefResult __cdecl Load(StarSystemID systemID);
    COMMON_API AsteroidSystemRefResult __cdecl Unload(StarSystemID systemID);
    COMMON_API void __cdecl Update(IObjDB* objDB, float dt);
    // Null for a system that is not loaded, but the call also registers it.
    COMMON_API AsteroidField* __cdecl CreateAsteroidField(StarSystemID systemID);
    COMMON_API AsteroidSystem* __cdecl Find(StarSystemID systemID);
}
