// CBase, a base of the universe.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "UniverseInternal.h"

#include "Common/Archetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Zone.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace CmnUniverse
{
    CBase::CBase()
    {
        NicknameID = NO_BASE_ID;
        Nickname.Clear();
        File.Clear();
        SystemID = NO_SYSTEM_ID;
        StridName = 0;
        ShipSml[0] = NO_ARCHETYPE_ID;
        ShipSml[1] = NO_ARCHETYPE_ID;
        ShipSml[2] = NO_ARCHETYPE_ID;
        ShipMdm[0] = NO_ARCHETYPE_ID;
        ShipMdm[1] = NO_ARCHETYPE_ID;
        ShipMdm[2] = NO_ARCHETYPE_ID;
        ShipLrg[0] = NO_ARCHETYPE_ID;
        ShipLrg[1] = NO_ARCHETYPE_ID;
        ShipLrg[2] = NO_ARCHETYPE_ID;
        TerrainTiny = NO_ARCHETYPE_ID;
        TerrainSml = NO_ARCHETYPE_ID;
        TerrainMdm = NO_ARCHETYPE_ID;
        TerrainLrg = NO_ARCHETYPE_ID;
        TerrainDyna01 = NO_ARCHETYPE_ID;
        TerrainDyna02 = NO_ARCHETYPE_ID;
        AutosaveForbidden = false;
        SpaceObjectID = NO_OBJECT_ID;
        SpaceObjectVisit = 0;
    }

    // Retail: 0x062d1ad0
    UniverseBaseID CBase::GetID() const { return NicknameID; }
    // Retail: 0x062a66a0
    char const* CBase::GetNickname() const { return Nickname.Value; }
    // Retail: 0x0629fb90
    int CBase::GetStridName() const { return StridName; }
    // Retail: 0x06263a70
    char const* CBase::GetFile() const { return File.Value; }
    // Retail: 0x06263bb0
    StarSystemID CBase::GetSystem() const { return SystemID; }

    // Retail: 0x0633ba50
    char const* CBase::GetBgcsBaseRunBy() const { return BgcsBaseRunBy.c_str(); }

    // Retail: 0x063275a0
    GameArchetypeID CBase::GetShipSml01() const { return ShipSml[0]; }
    // Retail: 0x063275c0
    GameArchetypeID CBase::GetShipSml02() const { return ShipSml[1]; }
    // Retail: 0x063275e0
    GameArchetypeID CBase::GetShipSml03() const { return ShipSml[2]; }
    // Retail: 0x0626c6b0
    GameArchetypeID CBase::GetShipMdm01() const { return ShipMdm[0]; }
    // Retail: 0x062a6690
    GameArchetypeID CBase::GetShipMdm02() const { return ShipMdm[1]; }
    // Retail: 0x062a33b0
    GameArchetypeID CBase::GetShipMdm03() const { return ShipMdm[2]; }
    // Retail: 0x0633ba60
    GameArchetypeID CBase::GetShipLrg01() const { return ShipLrg[0]; }
    // Retail: 0x062969c0
    GameArchetypeID CBase::GetShipLrg02() const { return ShipLrg[1]; }
    // Retail: 0x063390f0
    GameArchetypeID CBase::GetShipLrg03() const { return ShipLrg[2]; }
    // Retail: 0x0633ba70
    GameArchetypeID CBase::GetTerrainTiny() const { return TerrainTiny; }
    // Retail: 0x0633ba80
    GameArchetypeID CBase::GetTerrainSml() const { return TerrainSml; }
    // Retail: 0x0633ba90
    GameArchetypeID CBase::GetTerrainMdm() const { return TerrainMdm; }
    // Retail: 0x0633baa0
    GameArchetypeID CBase::GetTerrainLrg() const { return TerrainLrg; }
    // Retail: 0x0633bab0
    GameArchetypeID CBase::GetTerrainDyna01() const { return TerrainDyna01; }
    // Retail: 0x0633aff0
    GameArchetypeID CBase::GetTerrainDyna02() const { return TerrainDyna02; }
    // Retail: 0x0633bac0
    bool CBase::IsAutosaveForbidden() const { return AutosaveForbidden; }
    // Retail: 0x0633bad0
    void CBase::SetSystem(StarSystemID newSystemID) { SystemID = newSystemID; }
    // Retail: 0x0633baf0
    WorldObjectID CBase::GetSpaceObjectID() const { return SpaceObjectID; }
    // Retail: 0x0633bb10
    unsigned char CBase::GetSpaceObjectVisit() const { return SpaceObjectVisit; }
    // Retail: 0x0633bae0
    void CBase::SetSpaceObjectID(WorldObjectID newSpaceObjectID) { SpaceObjectID = newSpaceObjectID; }
    // Retail: 0x0633bb00
    void CBase::SetSpaceObjectVisit(unsigned char newVisit) { SpaceObjectVisit = newVisit; }
}
