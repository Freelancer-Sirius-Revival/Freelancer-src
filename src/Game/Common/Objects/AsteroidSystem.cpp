// The asteroid system: AsteroidSystem and AsteroidCube, plus the cube and asteroid id helpers.
//
// A cube creates its asteroids when an observer comes close. The fields are in AsteroidField.cpp,
// the asteroid objects in Asteroid.cpp.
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
#include "Math/X87Trig.h"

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
    // The cube id has y in bits 0-9, z in bits 10-20 and x in bits 21-31, in cells. The top bit of
    // each is the sign, so the limit is also the sign bit.
    constexpr unsigned CUBE_ID_XZ_CELLS = 0x400;
    constexpr unsigned CUBE_ID_Y_CELLS = 0x200;
    constexpr unsigned CUBE_ID_Z_SHIFT = 10;
    constexpr unsigned CUBE_ID_X_SHIFT = 21;

    // The asteroid id is the offset from the cube centre in cells of two metres: z in bits 0-9, y
    // in bits 10-19, x in bits 20-29. The top bit of each is the sign.
    constexpr unsigned ASTEROID_ID_CELL_SHIFT = 1;
    constexpr unsigned ASTEROID_ID_CELLS = 0x200;
    constexpr unsigned ASTEROID_ID_Y_SHIFT = 10;
    constexpr unsigned ASTEROID_ID_X_SHIFT = 20;

    // The generator of the CRT's rand(), here with its own state.
    constexpr unsigned LCG_MULTIPLIER = 214013;
    constexpr unsigned LCG_INCREMENT = 2531011u;
    constexpr unsigned LCG_OUTPUT_SHIFT = 16;
    // Scales an output to [0, 1).
    constexpr float LCG_OUTPUT_SCALE = 1.0f / (RAND_MAX + 1.0f);

    // Scales an output to [0, CUBE_TURN_CHOICES).
    constexpr int CUBE_TURN_CHOICES = 4;
    constexpr float CUBE_TURN_SCALE = CUBE_TURN_CHOICES * LCG_OUTPUT_SCALE;

    constexpr int MAX_FIELDS_PER_OBSERVER = 2;
} // namespace

void __cdecl ReadCubeSize(INIReader& reader, int& outCubeSize)
{
    int const cubeSize = (int)(long long)reader.GetValueFloat(0);
    if (cubeSize < 1)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Field] cube_size = %s is below 1 metre; the size stays %d\n",
                __FILE__, __LINE__, reader.GetFileName(), reader.GetValueString(0), outCubeSize);
        return;
    }
    outCubeSize = cubeSize;
}

// On a boundary the cube farther from zero. Zero is on the negative side.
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
    // Moves v by 0.1 away from zero before it truncates, for positions exactly on a boundary. The
    // ids depend on it.
    inline int NudgeTruncate(float v)
    {
        double const nudged = (v > 0.0f) ? (double)v + (double)0.1f : (double)v - (double)0.1f;
        return (int)(long long)nudged;
    }

    // The cell size per axis as a power of two: 7 is 128 m.
    int s_CubeIDCellShift[3] = {7, 7, 7};

    const DecompExtended::Key CUBE_ID_KEYS[] = {
        DecompExtended::IntList("AsteroidField", "cube_id_cell_shift", s_CubeIDCellShift, nullptr,
                              "7, 7, 7", DecompExtended::SIDE_MUST_MATCH, "log2 of metres",
                              "Cell size of the asteroid cube id along x, y and z as a power of "
                              "two (7: 128 m). Only one cube per cell is filled, so keep cells "
                              "no larger than cube_size. Ids reach 1024 cells from the centre "
                              "along x and z, 512 along y.")
            .Range(0.0, 31.0),
    };

    DecompExtended::Registration s_CubeIDKeysRegistration(CUBE_ID_KEYS);
} // namespace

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
        return NO_CUBE_ID;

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
    // A step of rand() that leaves the state of the process alone.
    inline unsigned NextLcgRaw(unsigned& seed)
    {
        seed = seed * LCG_MULTIPLIER + LCG_INCREMENT;
        return (seed >> LCG_OUTPUT_SHIFT) & RAND_MAX;
    }

    // By system id.
    std::map<unsigned, AsteroidSystem> s_AsteroidSystems;
} // namespace

// An empty cube leaves outOrient as it is.
// Retail: 0x062a4010
bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* outOrient, AxisRotations const& rot,
                                    float freq)
{
    unsigned randState = seed;
    unsigned warmCount = (NextLcgRaw(randState) >> 13) & 3;
    for (; warmCount != 0; --warmCount)
        randState = randState * LCG_MULTIPLIER + LCG_INCREMENT;

    if (freq >= 0.0f)
    {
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

    // The cosine is rounded, the sine is not; client and server need the same orientation.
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

// Retail: 0x062a6150
AsteroidCube::AsteroidCube(AsteroidField* ownerField)
    : CubeID(NO_CUBE_ID)
    , Owner(ownerField)
    , Size(0)
    , State(CUBE_STATE_UNKNOWN)
    , StateTimer(0.0f)
    , SystemID(0)
    , Empty(false)
{
    Pos = {0.0f, 0.0f, 0.0f};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
}

// Retail: 0x062a6190
AsteroidCube::~AsteroidCube()
{
    for (CObject* asteroid : Asteroids)
        asteroid->Release();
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

// The id of an asteroid comes from its offset in the turned cube.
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

    Empty = !ComputeCubeOrientation(CubeID, &Orient, rot, freq);
    if (Empty)
        return;

    FLIDMaker* maker = FLIDMaker::GetInstance();

    std::list<AsteroidCubeArchEntry> const& archList = cubeArch->ArchList;
    for (AsteroidCubeArchEntry const& entry : archList)
    {
        CAsteroid::CreateParms parms;
        parms.CubeID = CubeID;

        Vector const localOffset = RotateVector(Orient, entry.Extent);

        unsigned long asteroidLocalID = 0;
        if (!ComputeAsteroidID(localOffset, asteroidLocalID))
            continue;

        // The object id comes from both ids, so client and server get the same one.
        char nameBuf[64];
        std::sprintf(nameBuf, "%i%i", (int)CubeID, (int)asteroidLocalID);
        parms.ID = maker->CreateStaticID(nameBuf);

        parms.OwnerField = Owner;
        parms.Pos.x = Pos.x + localOffset.x;
        parms.Pos.y = Pos.y + localOffset.y;
        parms.Pos.z = Pos.z + localOffset.z;
        parms.Orient = MultiplyMatrices(Orient, entry.Orient);
        parms.AsteroidID = asteroidLocalID;
        parms.Mine = entry.Mine;
        parms.InstantKill = entry.InstantKill;

        // The engine writes the instance index through InitializeInstance, so the result is not
        // needed.
        CObject* newObj = CObject::Alloc(CObject::CLASS_ASTEROID);
        CAsteroid* newAsteroid = static_cast<CAsteroid*>(newObj);
        newAsteroid->SetSystem(SystemID);
        newAsteroid->Open(entry.Arch);
        entry.Arch->CreateInstance(newObj);
        newAsteroid->Init(parms);

        Asteroids.push_back(newObj);
    }
}

// The caller owns the list.
// Retail: 0x062a65c0
AsteroidMarker* AsteroidCube::GetChanges()
{
    // Only new and far cubes have changed.
    if (Empty)
        return nullptr;

    AsteroidMarker* head = nullptr;
    if (State != CUBE_STATE_ACTIVE && State != CUBE_STATE_FAR)
        return head;

    AsteroidMarker* prev = nullptr;
    for (CObject* asteroid : Asteroids)
    {
        CAsteroid* const rock = static_cast<CAsteroid*>(asteroid);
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

// Leaves outID as it is if the offset is too large.
// Retail: 0x062a66c0
bool AsteroidCube::ComputeAsteroidID(Vector const& posIn, unsigned long& outID)
{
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

// Retail: 0x062a4250
AsteroidSystem::AsteroidSystem()
    : RefCount(0)
    , SystemID(0)
{
    FindIter = Fields.end();
}

// Retail: 0x062a42b0
AsteroidSystem::~AsteroidSystem()
{
    for (AsteroidField* field : Fields)
        field->Release();
}

// The system holds the first reference to the field.
// Retail: 0x062a4410
AsteroidField* AsteroidSystem::CreateField()
{
    Fields.push_back(new AsteroidField());
    AsteroidField* field = Fields.back();
    ++field->m_RefCount;
    field->m_SystemID = SystemID;
    return field;
}

// At most two fields per ship.
// Retail: 0x062a44c0
void AsteroidSystem::Update(IObjDB* objDB, float dt)
{
    for (AsteroidField* field : Fields)
        field->FlushChanges();

    {
        ObjDBCursor cursor(OBJ_SHIP_MASK);

        for (;;)
        {
            IObjRW* candidate = objDB->GetNext(&cursor);
            if (candidate == nullptr)
                break;

            bool usingTradelane = false;
            (void)candidate->IsUsingTradelane(&usingTradelane);
            if (usingTradelane)
                continue;

            Vector pos = candidate->GetPosition();
            // A ship looks along -z.
            Matrix const& rotation = candidate->GetTransform().rotation;
            Vector dir;
            dir.x = -rotation.e[0][2];
            dir.y = -rotation.e[1][2];
            dir.z = -rotation.e[2][2];

            int populatedCount = 0;
            for (AsteroidField* field : Fields)
            {
                if (!field->NearField(pos))
                    continue;
                ++populatedCount;
                field->PopulateAsteroids(pos, dir);
                if (populatedCount >= MAX_FIELDS_PER_OBSERVER)
                    break;
            }
        }
    }

    for (AsteroidField* field : Fields)
        field->Update(dt);
}

// Retail: 0x062a4600
int AsteroidSystem::AddRef()
{
    return ++RefCount;
}

// Only Unload deletes a system.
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

// ASTEROID_SYSTEM_ONLY_REFERENCE for a new system, else ASTEROID_SYSTEM_SHARED.
// Retail: 0x062a3bb0
int __cdecl Load(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it != s_AsteroidSystems.end())
    {
        ++it->second.RefCount;
        return ASTEROID_SYSTEM_SHARED;
    }
    it = s_AsteroidSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                  std::forward_as_tuple()).first;
    ++it->second.RefCount;
    it->second.SystemID = systemID;
    return ASTEROID_SYSTEM_ONLY_REFERENCE;
}

// ASTEROID_SYSTEM_ONLY_REFERENCE if this was the last reference, else ASTEROID_SYSTEM_SHARED.
// Retail: 0x062a3e80
int __cdecl Unload(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(systemID);
    if (it == s_AsteroidSystems.end())
        return ASTEROID_SYSTEM_UNKNOWN;
    if (--it->second.RefCount != 0)
        return ASTEROID_SYSTEM_SHARED;
    s_AsteroidSystems.erase(it);
    return ASTEROID_SYSTEM_ONLY_REFERENCE;
}

// Only the system of objDB.
// Retail: 0x062a3ef0
void __cdecl Update(IObjDB* objDB, float dt)
{
    Universe::ISystem const* const system = objDB->GetZoneDB();
    unsigned const currentSystemID = system->GetID();
    std::map<unsigned, AsteroidSystem>::iterator it = s_AsteroidSystems.find(currentSystemID);
    if (it != s_AsteroidSystems.end())
        it->second.Update(objDB, dt);
}

// The first call for a system only loads it and returns null.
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
