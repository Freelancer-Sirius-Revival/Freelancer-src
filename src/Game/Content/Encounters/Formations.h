// The [Formation] sections of missions\formations.ini.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <map>
#include <vector>

class INIReader;

void SetMatrixIdentity(Matrix* mat);

struct FormationSlot
{
    Vector Position;           // relative to the leader
    Matrix Orientation;        // always the identity after loading
    bool PlayerSlot;           // "pl_pos"
};

struct Formation
{
    IDString Nickname{};
    Vector Position = {0.0f, 0.0f, 0.0f};       // zero after loading
    Matrix Orientation = {1.0f, 0.0f, 0.0f,     // the identity after loading
                          0.0f, 1.0f, 0.0f,
                          0.0f, 0.0f, 1.0f};
    std::vector<FormationSlot> Slots;

    int CountPlayerSlots() const;
    int CountShipSlots() const;
    // In world space. The zero vector for an unknown index.
    Vector GetSlotPosition(unsigned int index) const;
    // In world space. False for an unknown index, with both outputs unchanged.
    bool GetSlotTransform(unsigned int index, Vector* outPosition,
                          Matrix* outOrientation) const;
    // index must be valid.
    bool IsPlayerSlot(int index) const;
};

void __cdecl LoadFormation(INIReader* reader);
void __cdecl ClearFormations();
Formation* __cdecl FindFormation(unsigned int formationID);
