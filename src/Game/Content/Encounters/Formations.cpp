// The [Formation] sections of missions\formations.ini.
//
// Retail: Content.dll.

#include "Formations.h"

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "X86Math/X86Math.h"

#include <cstdlib>
#include <utility>
#include <vector>

std::map<unsigned int, Formation> g_Formations;

// Retail: 0x06efc7a0
void SetMatrixIdentity(Matrix* mat)
{
    MatrixSetIdentity(*mat);
}

// Retail: 0x06efcac0
int Formation::CountPlayerSlots() const
{
    int count = 0;
    for (FormationSlot const& slot : Slots)
    {
        if (slot.PlayerSlot)
            ++count;
    }
    return count;
}

// Retail: 0x06efcaf0
int Formation::CountShipSlots() const
{
    int count = 0;
    for (FormationSlot const& slot : Slots)
    {
        if (!slot.PlayerSlot)
            ++count;
    }
    return count;
}

// The zero vector for an unknown index.
// Retail: 0x06efcb20
Vector Formation::GetSlotPosition(unsigned int index) const
{
    Vector result;
    if (index < Slots.size())
    {
        Vector const rotated = RotateVector(Orientation, Slots[index].Position);
        result.x = rotated.x + Position.x;
        result.y = rotated.y + Position.y;
        result.z = rotated.z + Position.z;
        return result;
    }
    result = {0.0f, 0.0f, 0.0f};
    return result;
}

// An unknown index returns false and leaves both outputs as they are.
// Retail: 0x06efcbe0
bool Formation::GetSlotTransform(unsigned int index, Vector* outPosition,
                                  Matrix* outOrientation) const
{
    if (index >= Slots.size())
        return false;

    FormationSlot const& slot = Slots[index];
    Vector const rotated = RotateVector(Orientation, slot.Position);
    Vector world;
    world.x = rotated.x + Position.x;
    world.y = rotated.y + Position.y;
    world.z = rotated.z + Position.z;
    *outPosition = world;

    *outOrientation = MultiplyMatrices(Orientation, slot.Orientation);
    return true;
}

// False for an index without a slot.
// Retail: 0x06efccd0
bool Formation::IsPlayerSlot(int index) const
{
    return index >= 0 && index < (int)Slots.size() && Slots[index].PlayerSlot;
}

// The reader is at a [Formation] header. pos is a place for a ship, pl_pos for a player.
// Retail: 0x06efccf0
void __cdecl LoadFormation(INIReader* reader)
{
    Formation formation;
    formation.Nickname.Clear();
    formation.Position = {0.0f, 0.0f, 0.0f};
    SetMatrixIdentity(&formation.Orientation);

    IDString key;
    key.Clear();

    Matrix slotOrientation;
    SetMatrixIdentity(&slotOrientation);

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            unsigned int id = CreateID(reader->GetValueString());
            key.ID = id;
            formation.Nickname.ID = id;
        }
        else if (reader->IsValue("pos"))
        {
            FormationSlot slot;
            slot.Position = reader->GetVector();
            slot.Orientation = slotOrientation;
            slot.PlayerSlot = false;
            formation.Slots.insert(formation.Slots.end(), slot);
        }
        else if (reader->IsValue("pl_pos"))
        {
            FormationSlot slot;
            slot.Position = reader->GetVector();
            slot.Orientation = slotOrientation;
            slot.PlayerSlot = true;
            formation.Slots.insert(formation.Slots.end(), 1, slot);
        }
    }

    // The first formation with a nickname counts.
    g_Formations.insert(std::pair<unsigned int const, Formation>(key.ID, formation));
}

// Retail: 0x06efd070
void __cdecl ClearFormations()
{
    for (auto& [formationID, formation] : g_Formations)
    {
        formation.Slots.clear();
    }
    g_Formations.clear();
}

// Retail: 0x06efd1a0
Formation* __cdecl FindFormation(unsigned int const* formationID)
{
    std::map<unsigned int, Formation>::iterator it = g_Formations.find(*formationID);
    if (it == g_Formations.end())
        return nullptr;
    return &it->second;
}
