// The asteroid system: AsteroidSystem and AsteroidCube, plus the cube and asteroid id helpers.
//
// AsteroidSystem keeps the asteroid fields of the universe and updates them around the
// observers each frame; an AsteroidCube is one cell of a field that creates its asteroids
// (ids, positions, orientations) when an observer comes close. Fields are in
// AsteroidField.cpp, the asteroid objects in Asteroid.cpp.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#include "Common/AsteroidSystem.h"
#include "Common/Asteroid.h"
#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "Common/Csys.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"        // x87 sine and cosine for ComputeCubeOrientation

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <utility>

namespace CmnAsteroid
{
// Constants local to this file.
namespace
{
    // ComputeCubeID packs each axis as a cell count and a sign bit: y in bits 0-9, z in bits
    // 10-20 and x in bits 21-31. The count limit of an axis is also its sign bit.
    constexpr unsigned CUBE_ID_XZ_CELLS = 0x400;
    constexpr unsigned CUBE_ID_Y_CELLS = 0x200;
    constexpr unsigned CUBE_ID_Z_SHIFT = 10;
    constexpr unsigned CUBE_ID_X_SHIFT = 21;

    // ComputeAsteroidID packs the offset from the cube centre in two-metre cells (a shift by
    // one), each axis as a cell count and a sign bit: z in bits 0-9, y in bits 10-19 and x in
    // bits 20-29. The count limit is also the sign bit.
    constexpr unsigned ASTEROID_ID_CELL_SHIFT = 1;
    constexpr unsigned ASTEROID_ID_CELLS = 0x200;
    constexpr unsigned ASTEROID_ID_Y_SHIFT = 10;
    constexpr unsigned ASTEROID_ID_X_SHIFT = 20;

    // The CRT rand() generator, which ComputeCubeOrientation runs on its own state. An output
    // is the 15 bits above bit 16 of the state.
    constexpr unsigned LCG_MULTIPLIER = 214013;
    constexpr unsigned LCG_INCREMENT = 2531011u;
    constexpr unsigned LCG_OUTPUT_SHIFT = 16;
    // Scales an output to [0, 1).
    constexpr float LCG_OUTPUT_SCALE = 1.0f / (RAND_MAX + 1.0f);

    // The turns per axis a cube chooses from (AxisRotations::Angles), and the scale of an
    // output to [0, CUBE_TURN_CHOICES).
    constexpr int CUBE_TURN_CHOICES = 4;
    constexpr float CUBE_TURN_SCALE = CUBE_TURN_CHOICES * LCG_OUTPUT_SCALE;

    // The most nearby fields AsteroidSystem::Update populates for one observer.
    constexpr int MAX_FIELDS_PER_OBSERVER = 2;
} // namespace

// ============================================================================
// Free functions
// ============================================================================

// Choose the cube centre away from zero at a grid boundary. Zero takes the negative side.
// Retail: 0x062a2ff0
int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize)
{
    if (coord > 0)
        return (coord / cubeSize) * cubeSize + halfSize;
    return (coord / cubeSize) * cubeSize - halfSize;
}

// Helpers local to this file.
namespace
{
    // The per-axis "nudge then truncate" step of ComputeCubeID, ComputeAsteroidID and
    // AsteroidField::CreateCubeID / ClosestCubePos: +0.1f when greater than zero, -0.1f for
    // less, equal and unordered. The sum stays on the x87 stack; the conversion truncates to
    // 64 bits and keeps the low 32.
    inline int NudgeTruncate(float v)
    {
        double const nudged = (v > 0.0f) ? (double)v + (double)0.1f : (double)v - (double)0.1f;
        return (int)(long long)nudged;
    }

    // ComputeCubeID's cell size per axis (x, y, z) as a power of two: 2^shift metres.
    int s_CubeIDCellShift[3] = {7, 7, 7};

    const DecompExtended::Key CUBE_ID_KEYS[] = {
        DecompExtended::IntList("AsteroidField", "cube_id_cell_shift", s_CubeIDCellShift, nullptr,
                              "7, 7, 7", DecompExtended::SIDE_MUST_MATCH, "log2 of metres",
                              "Cell size of the asteroid cube id along x, y and z, as a power of "
                              "two (7: 128 m). The id reaches 1024 cells along x and z and 512 "
                              "along y each way from the system's centre (7: 131 km and 65 km). "
                              "Cubes in one cell share an id and only one of them is filled: "
                              "keep the cell at or below the fields' cube_size.")
            .Range(0.0, 31.0),
    };

    DecompExtended::Registration s_CubeIDKeysRegistration(CUBE_ID_KEYS);
} // namespace

// Pack sign and magnitude per axis, from low to high bits in Y, Z, X order.
// Retail: 0x062a6010
unsigned long __cdecl ComputeCubeID(Vector const& pos)
{
    long x = NudgeTruncate(pos.x);
    long y = NudgeTruncate(pos.y);
    long z = NudgeTruncate(pos.z);

    unsigned gridX = (unsigned)std::abs(x) >> s_CubeIDCellShift[0];
    unsigned gridY = (unsigned)std::abs(y) >> s_CubeIDCellShift[1];
    unsigned gridZ = (unsigned)std::abs(z) >> s_CubeIDCellShift[2];

    if (gridX >= CUBE_ID_XZ_CELLS || gridY >= CUBE_ID_Y_CELLS || gridZ >= CUBE_ID_XZ_CELLS)
        return 0;

    if (x < 0)
        gridX |= CUBE_ID_XZ_CELLS;
    if (z < 0)
        gridZ |= CUBE_ID_XZ_CELLS;
    if (y < 0)
        gridY |= CUBE_ID_Y_CELLS;

    return (gridZ << CUBE_ID_Z_SHIFT) | gridY | (gridX << CUBE_ID_X_SHIFT);
}

// Helpers local to this file.
namespace
{
    // CRT-rand()-style LCG. The state is reseeded from the seed on every
    // ComputeCubeOrientation call; a local seed does that without touching the process-wide
    // rand() stream.
    inline unsigned NextLcgRaw(unsigned& seed)
    {
        seed = seed * LCG_MULTIPLIER + LCG_INCREMENT;
        return (seed >> LCG_OUTPUT_SHIFT) & RAND_MAX;
    }

    // Flag that starts true and is never written; gates AsteroidSystem::Update's observer scan
    // (re-read per candidate). Its siblings s_AsteroidGridSearch / s_AsteroidAheadSearch are in
    // AsteroidField.cpp.
    bool s_AsteroidObserverScan = true;

    // The system registry, keyed by system id.
    std::map<unsigned, AsteroidSystem> s_AsteroidSystems;
} // namespace

// The seed selects both occupancy and rotation. An empty cube leaves the matrix untouched.
// Retail: 0x062a4010
bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* outOrient, AxisRotations const& rot,
                                    float freq)
{
    // freq is the probability of an empty cube.
    unsigned randState = seed;
    unsigned warmCount = (NextLcgRaw(randState) >> 13) & 3;
    for (; warmCount != 0; --warmCount)
        randState = randState * LCG_MULTIPLIER + LCG_INCREMENT;

    if (freq >= 0.0f)
    {
        // Only an ordered "less" makes the cube empty; unordered continues.
        double const prob = (double)NextLcgRaw(randState) * LCG_OUTPUT_SCALE;
        if (prob < freq)
            return false;
    }

    int axisIndices[3];
    for (int axis = 0; axis < 3; ++axis)
    {
        int idx = (int)((double)NextLcgRaw(randState) * CUBE_TURN_SCALE);
        if (idx < 0) idx = 0;
        if (idx > CUBE_TURN_CHOICES - 1) idx = CUBE_TURN_CHOICES - 1;
        axisIndices[axis] = idx;
    }

    float const angleX = rot.Angles[0][axisIndices[0]];
    float const angleY = rot.Angles[1][axisIndices[1]];
    float const angleZ = rot.Angles[2][axisIndices[2]];

    // Row-mixing rotations applied in place; the second axis uses the opposite sign order. The
    // cosine is rounded to float; the sine
    // stays on the x87 stack until the row loop ends.
    double c = X87CosF((double)angleX);
    double s = X87Sin((double)angleX);
    for (int col = 0; col < 3; ++col)
    {
        float const a = outOrient->e[1][col];
        float const b = outOrient->e[2][col];
        outOrient->e[1][col] = (float)(a * c - b * s);
        outOrient->e[2][col] = (float)(b * c + a * s);
    }

    c = X87CosF((double)angleY);
    s = X87Sin((double)angleY);
    for (int col = 0; col < 3; ++col)
    {
        float const a = outOrient->e[0][col];
        float const b = outOrient->e[2][col];
        outOrient->e[0][col] = (float)(a * c + b * s);
        outOrient->e[2][col] = (float)(b * c - a * s);
    }

    c = X87CosF((double)angleZ);
    s = X87Sin((double)angleZ);
    for (int col = 0; col < 3; ++col)
    {
        float const a = outOrient->e[0][col];
        float const b = outOrient->e[1][col];
        outOrient->e[0][col] = (float)(a * c - b * s);
        outOrient->e[1][col] = (float)(b * c + a * s);
    }

    return true;
}

// ============================================================================
// AsteroidCube implementation
// ============================================================================

// Retail: 0x062a6150
AsteroidCube::AsteroidCube(AsteroidField* ownerField)
    : CubeID(0)
    , Owner(ownerField)
    , Size(0)
    , State(CUBE_STATE_UNKNOWN)
    , StateTimer(0.0f)
    , SystemID(0)
    , Empty(false)
{
    // CubeID, Pos and SystemID start at zero, Orient at identity.
    Pos = {0.0f, 0.0f, 0.0f};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
}

// Retail: 0x062a6190
AsteroidCube::~AsteroidCube()
{
    for (std::list<CObject*>::iterator it = Asteroids.begin(); it != Asteroids.end(); ++it)
        (*it)->Release();
    Asteroids.clear();
}

// Retail: 0x062a3020
Vector AsteroidCube::GetPos()
{
    return Pos;
}

// Retail: 0x062a3040
Matrix AsteroidCube::GetOrient()
{
    return Orient;
}

// Retail: 0x062a66a0
unsigned long AsteroidCube::GetID()
{
    return CubeID;
}

// Retail: 0x062a6690
CubeState AsteroidCube::GetState()
{
    return State;
}

// Retail: 0x062a66b0
void AsteroidCube::SetSize(int sizeValue)
{
    Size = sizeValue;
}

// Retail: 0x062a3060
void AsteroidCube::SetSystem(unsigned systemIDValue)
{
    SystemID = systemIDValue;
}

// Retail: 0x062a33e0
void AsteroidCube::SetState(CubeState stateValue)
{
    State = stateValue;
}

// Use the cube ID as the seed and derive each rock ID from its rotated local offset.
// Retail: 0x062a6260
void AsteroidCube::Init(Vector const& posIn, unsigned long cubeIDValue,
                          AsteroidCubeArch* cubeArch,
                          AxisRotations const& rot, float freq)
{
    CubeID = cubeIDValue;
    Pos = posIn;
    StateTimer = 0.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;

    // An empty cube spawns nothing.
    Empty = !ComputeCubeOrientation(CubeID, &Orient, rot, freq);
    if (Empty)
        return;

    // Per-archetype spawn loop.
    FLIDMaker* maker = FLIDMaker::GetInstance();

    std::list<AsteroidCubeArchEntry> const& archList = cubeArch->ArchList;
    for (std::list<AsteroidCubeArchEntry>::const_iterator it = archList.begin(); it != archList.end(); ++it)
    {
        AsteroidCubeArchEntry const& entry = *it;

        // The record is reset every iteration through CreateParms' default member
        // initialisers; the CAsteroid-specific fields are set below.
        CAsteroid::CreateParms parms;
        parms.MarkedByPlayerID = 0;
        // CAsteroid::Init copies CubeID to m_CubeID.
        parms.AsteroidID = 0;
        parms.CubeID = CubeID;

        // The rock's offset from the cube centre.
        Vector localOffset;
        Acquire3DMathEngine()->TransformMatrix(localOffset, Orient, entry.Extent);

        // The id is computed from the offset, before Pos is added.
        unsigned long asteroidLocalID = 0;
        if (!ComputeAsteroidID(localOffset, asteroidLocalID))
            continue;

        // The rock's FLID nickname.
        char nameBuf[64];
        std::sprintf(nameBuf, "%i%i", (int)CubeID, (int)asteroidLocalID);
        parms.ID = maker->CreateStaticID(nameBuf);

        parms.OwnerField = Owner;
        parms.Pos.x = Pos.x + localOffset.x;
        parms.Pos.y = Pos.y + localOffset.y;
        parms.Pos.z = Pos.z + localOffset.z;
        // The rock's orientation.
        Matrix rockOrient;
        Acquire3DMathEngine()->MulMatrix(rockOrient, Orient, entry.Orient);
        parms.Orient = rockOrient;
        parms.AsteroidID = asteroidLocalID;
        parms.Mine = entry.Mine;
        parms.InstantKill = entry.InstantKill;

        // The system id is set directly, not via CreateParms.
        // CreateInstance's result is discarded (the engine writes the id through
        // InitializeInstance).
        CObject* newObj = CObject::Alloc(CObject::CLASS_ASTEROID);
        CAsteroid* newAsteroid = static_cast<CAsteroid*>(newObj);
        newAsteroid->SetSystem(SystemID);
        newAsteroid->Open(entry.Arch);
        entry.Arch->CreateInstance(newObj);
        newAsteroid->Init(parms); // non-virtual CAsteroid::Init

        Asteroids.push_back(newObj);
    }
}

// Return a newly allocated chain for the field to collect and release.
// Retail: 0x062a65c0
AsteroidMarker* AsteroidCube::GetChanges()
{
    // Only CUBE_STATE_ACTIVE or CUBE_STATE_FAR cubes report: one marker per asteroid, in list
    // order, linked through Next.
    if (Empty)
        return nullptr;

    AsteroidMarker* head = nullptr;
    if (State != CUBE_STATE_ACTIVE && State != CUBE_STATE_FAR)
        return head;

    AsteroidMarker* prev = nullptr;
    for (std::list<CObject*>::iterator it = Asteroids.begin(); it != Asteroids.end(); ++it)
    {
        CAsteroid* const rock = static_cast<CAsteroid*>(*it);
        AsteroidMarker* marker = new AsteroidMarker();
        marker->CubeID = CubeID;
        marker->AsteroidID = rock->GetAsteroidID();
        marker->ObjID = rock->GetID();
        marker->CubeActive = (State == CUBE_STATE_ACTIVE);
        marker->Mine = rock->IsMine();
        marker->InstantKill = rock->IsInstantKill();
        if (head == nullptr)
            head = marker;
        else
            prev->Next = marker;
        prev = marker;
    }
    return head;
}

// Encode cube-relative offsets in two-metre cells. Out-of-range positions leave outID alone.
// Retail: 0x062a66c0
bool AsteroidCube::ComputeAsteroidID(Vector const& posIn, unsigned long& outID)
{
    // Does not touch *this. Packs abs(nudged coord) >> 1 per axis (10 bits, sign in bit 9);
    // outID is written only on success.
    int const roundedX = NudgeTruncate(posIn.x);
    int const roundedY = NudgeTruncate(posIn.y);
    int const roundedZ = NudgeTruncate(posIn.z);

    unsigned idX = (unsigned)std::abs(roundedX) >> ASTEROID_ID_CELL_SHIFT;
    unsigned idY = (unsigned)std::abs(roundedY) >> ASTEROID_ID_CELL_SHIFT;
    unsigned idZ = (unsigned)std::abs(roundedZ) >> ASTEROID_ID_CELL_SHIFT;

    if (idX >= ASTEROID_ID_CELLS || idY >= ASTEROID_ID_CELLS || idZ >= ASTEROID_ID_CELLS)
        return false;

    if (roundedX < 0)
        idX |= ASTEROID_ID_CELLS;
    if (roundedY < 0)
        idY |= ASTEROID_ID_CELLS;
    if (roundedZ < 0)
        idZ |= ASTEROID_ID_CELLS;

    outID = idZ | (idY << ASTEROID_ID_Y_SHIFT) | (idX << ASTEROID_ID_X_SHIFT);
    return true;
}

// ============================================================================
// AsteroidSystem implementation
// ============================================================================

// Retail: 0x062a4250
AsteroidSystem::AsteroidSystem()
    : RefCount(0)
    , SystemID(0)
{
    // FindIter starts at end(), so FindNext before any FindFirst returns null.
    FindIter = Fields.end();
}

// Retail: 0x062a42b0
AsteroidSystem::~AsteroidSystem()
{
    SystemID = 0;
    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->Release();
}

// The system holds the initial reference to the new field.
// Retail: 0x062a4410
AsteroidField* AsteroidSystem::CreateField()
{
    Fields.push_back(new AsteroidField());
    AsteroidField* field = Fields.back();
    ++field->m_RefCount;
    field->m_SystemID = SystemID;
    return field;
}

// Flush previous changes, populate up to two fields per ship, then age unvisited cubes.
// Retail: 0x062a44c0
void AsteroidSystem::Update(IObjDB* objDB, float dt)
{
    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->FlushChanges();

    // Observer scan, re-tested against s_AsteroidObserverScan before every candidate.
    {
        // The IObjDB::GetNext cursor, built once.
        ObjDBCursor cursor(OBJ_SHIP_MASK);

        while (s_AsteroidObserverScan)
        {
            IObjRW* candidate = objDB->GetNext(&cursor);
            if (candidate == nullptr)
                break;

            // Objects on a trade lane are skipped.
            bool usingTradelane = false;
            (void)candidate->IsUsingTradelane(&usingTradelane);
            if (usingTradelane)
                continue;

            Vector pos = candidate->GetPosition();
            // dir is the negated third column of the rotation.
            Matrix const& rotation = candidate->GetTransform().rotation;
            Vector dir;
            dir.x = -rotation.e[0][2];
            dir.y = -rotation.e[1][2];
            dir.z = -rotation.e[2][2];

            // At most two nearby fields are populated per observer.
            int populatedCount = 0;
            for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
            {
                if (!(*it)->NearField(pos))
                    continue;
                ++populatedCount;
                (*it)->PopulateAsteroids(pos, dir);
                if (populatedCount >= MAX_FIELDS_PER_OBSERVER)
                    break;
            }
        }
    }

    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->Update(dt);
}

// Retail: 0x062a4600
int AsteroidSystem::AddRef()
{
    return ++RefCount;
}

// Only Unload removes a system from the registry.
// Retail: 0x062a4610
int AsteroidSystem::Release()
{
    return --RefCount;
}

// Retail: 0x062a4620
AsteroidField* AsteroidSystem::FindFirst()
{
    FindIter = Fields.begin();
    if (FindIter == Fields.end())
        return nullptr;
    return *FindIter;
}

// Retail: 0x062a4640
AsteroidField* AsteroidSystem::FindNext()
{
    if (FindIter == Fields.end())
        return nullptr;
    ++FindIter;
    if (FindIter == Fields.end())
        return nullptr;
    return *FindIter;
}

// ============================================================================
// Global registry (CmnAsteroid::Load/Unload/Find/Update/CreateAsteroidField)
// ============================================================================

// Acquire a system reference. Return 1 for a new entry or 2 for an existing one.
// Retail: 0x062a3bb0
int __cdecl Load(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it != s_AsteroidSystems.end())
    {
        ++it->second.RefCount;
        return 2;
    }
    it = s_AsteroidSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                  std::forward_as_tuple()).first;
    ++it->second.RefCount;
    it->second.SystemID = systemID;
    return 1;
}

// Return 0 for an unknown system, 1 for the last release or 2 for a remaining reference.
// Retail: 0x062a3e80
int __cdecl Unload(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it == s_AsteroidSystems.end())
        return 0;
    if (--it->second.RefCount != 0)
        return 2;
    s_AsteroidSystems.erase(it);
    return 1;
}

// Only update the system that owns this object database.
// Retail: 0x062a3ef0
void __cdecl Update(IObjDB* objDB, float dt)
{
    Universe::ISystem const* const system = objDB->GetZoneDB();
    unsigned const currentSystemID = system->GetID();
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(currentSystemID);
    if (it != s_AsteroidSystems.end())
        it->second.Update(objDB, dt);
}

// The first call for an unknown system registers it and returns null.
// Retail: 0x062a3f60
AsteroidField* __cdecl CreateAsteroidField(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it == s_AsteroidSystems.end())
    {
        Load(systemID);
        return nullptr;
    }
    return it->second.CreateField();
}

// Retail: 0x062a3fc0
AsteroidSystem* __cdecl Find(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it == s_AsteroidSystems.end())
        return nullptr;
    return &it->second;
}

}
