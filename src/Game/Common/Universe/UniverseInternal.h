// The classes behind Universe::ISystem and Universe::IBase, for Common.dll only.

#pragma once

#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "Common/Watchable.h"

#include <list>
#include <vector>

namespace CmnUniverse
{
    // A star system.
    // Retail: Common.dll, struct SYSTEM
    struct CSystem : public Universe::ISystem, public CCommReferrable
    {
    private:
        std::vector<Universe::SystemConnection> m_Connections;
        std::list<Universe::SystemZone> m_Zones;
        mutable ISpatialPartition* m_Spatial;
        unsigned m_SpaceMusicID;

    public:
        CSystem();
        ~CSystem();

        StarSystemID GetID() const override;
        FixedString<64> const& GetMsgIDPrefix() const override;
        char const* GetNickname() const override;
        int GetStridName() const override;
        int GetIDsInfo() const override;
        char const* GetFile() const override;
        std::list<Universe::SystemZone> const* GetZones() const override;
        ISpatialPartition* GetZoneTree() const override;
        unsigned GetSphereProperties(Geometry::Sphere const* query) const override;
        unsigned GetNestedProperties(Geometry::Sphere const* query) const override;
        Universe::IZone const* GetSmallestZoneAt(Vector const* point) const override;
        Universe::IZone const* GetSmallestPhysicalZoneAt(Vector const* point) const override;
        Universe::IZone const* GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const override;
        int GetConnectionCount() const override;
        bool GetConnection(unsigned index, Universe::SystemConnection* out) const override;
        int GetObjectCount() const override;
        bool GetSystemObject(unsigned index, Universe::SystemObject* out) const override;
        Vector const* GetPos() const override;
        unsigned char GetVisit() const override;
        void SetVisit(unsigned char newVisit) override;
        float GetNavMapScale() const override;
        unsigned GetSpaceMusic() const override;

        std::list<Universe::SystemZone> const& GetZoneList() const { return m_Zones; }
        void AddConnection(Universe::SystemConnection const& connection) { m_Connections.push_back(connection); }
        void AddZone(Universe::SystemZone const& zone) { m_Zones.push_back(zone); }
        void SetSpaceMusicID(unsigned value) { m_SpaceMusicID = value; }

    private:
        // Builds the tree at the first call.
        ISpatialPartition* BuildZoneTree() const;
        template <typename Accept>
        Universe::IZone const* FindSmallestZone(Vector const& point, float queryRadius, Accept accept) const;
    };

    // A base.
    // Retail: Common.dll, struct BASE
    struct CBase : public Universe::IBase
    {
        CBase();

        UniverseBaseID GetID() const override;
        char const* GetNickname() const override;
        int GetStridName() const override;
        char const* GetFile() const override;
        StarSystemID GetSystem() const override;
        char const* GetBgcsBaseRunBy() const override;
        GameArchetypeID GetShipSml01() const override;
        GameArchetypeID GetShipSml02() const override;
        GameArchetypeID GetShipSml03() const override;
        GameArchetypeID GetShipMdm01() const override;
        GameArchetypeID GetShipMdm02() const override;
        GameArchetypeID GetShipMdm03() const override;
        GameArchetypeID GetShipLrg01() const override;
        GameArchetypeID GetShipLrg02() const override;
        GameArchetypeID GetShipLrg03() const override;
        GameArchetypeID GetTerrainTiny() const override;
        GameArchetypeID GetTerrainSml() const override;
        GameArchetypeID GetTerrainMdm() const override;
        GameArchetypeID GetTerrainLrg() const override;
        GameArchetypeID GetTerrainDyna01() const override;
        GameArchetypeID GetTerrainDyna02() const override;
        bool IsAutosaveForbidden() const override;
        void SetSystem(StarSystemID newSystemID) override;
        WorldObjectID GetSpaceObjectID() const override;
        unsigned char GetSpaceObjectVisit() const override;
        void SetSpaceObjectID(WorldObjectID newSpaceObjectID) override;
        void SetSpaceObjectVisit(unsigned char newVisit) override;
    };

    // Reads the file of the system, unless it was the last one that was asked. The list is valid until
    // the objects of another system are read (Universe.cpp).
    std::vector<Universe::SystemObject> const& GetSystemObjects(CSystem const& system);
}
