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

        unsigned GetID() const override;
        const FixedString<64>& GetMsgIDPrefix() const override;
        const char* GetNickname() const override;
        int GetStridName() const override;
        int GetIDsInfo() const override;
        const char* GetFile() const override;
        const std::list<Universe::SystemZone>* GetZones() const override;
        ISpatialPartition* GetZoneTree() const override;
        unsigned GetSphereProperties(const Geometry::Sphere* query) const override;
        unsigned GetNestedProperties(const Geometry::Sphere* query) const override;
        const Universe::IZone* GetSmallestZoneAt(const Vector* point) const override;
        const Universe::IZone* GetSmallestPhysicalZoneAt(const Vector* point) const override;
        const Universe::IZone* GetSmallestZoneWithPropertiesAt(const Vector* point, unsigned mask) const override;
        int GetConnectionCount() const override;
        bool GetConnection(unsigned index, Universe::SystemConnection* out) const override;
        int GetObjectCount() const override;
        bool GetSystemObject(unsigned index, Universe::SystemObject* out) const override;
        const Vector* GetPos() const override;
        unsigned char GetVisit() const override;
        void SetVisit(unsigned char newVisit) override;
        float GetNavMapScale() const override;
        unsigned GetSpaceMusic() const override;

        const std::list<Universe::SystemZone>& GetZoneList() const { return m_Zones; }
        void AddConnection(const Universe::SystemConnection& connection) { m_Connections.push_back(connection); }
        void AddZone(const Universe::SystemZone& zone) { m_Zones.push_back(zone); }
        void SetSpaceMusicID(unsigned value) { m_SpaceMusicID = value; }

    private:
        // Builds the tree at the first call.
        ISpatialPartition* BuildZoneTree() const;
        template <typename Accept>
        const Universe::IZone* FindSmallestZone(const Vector& point, float queryRadius, Accept accept) const;
    };

    // A base.
    // Retail: Common.dll, struct BASE
    struct CBase : public Universe::IBase
    {
        CBase();

        unsigned GetID() const override;
        const char* GetNickname() const override;
        int GetStridName() const override;
        const char* GetFile() const override;
        unsigned GetSystem() const override;
        const char* GetBgcsBaseRunBy() const override;
        unsigned GetShipSml01() const override;
        unsigned GetShipSml02() const override;
        unsigned GetShipSml03() const override;
        unsigned GetShipMdm01() const override;
        unsigned GetShipMdm02() const override;
        unsigned GetShipMdm03() const override;
        unsigned GetShipLrg01() const override;
        unsigned GetShipLrg02() const override;
        unsigned GetShipLrg03() const override;
        unsigned GetTerrainTiny() const override;
        unsigned GetTerrainSml() const override;
        unsigned GetTerrainMdm() const override;
        unsigned GetTerrainLrg() const override;
        unsigned GetTerrainDyna01() const override;
        unsigned GetTerrainDyna02() const override;
        bool IsAutosaveForbidden() const override;
        void SetSystem(unsigned newSystemID) override;
        unsigned GetSpaceObjectID() const override;
        unsigned char GetSpaceObjectVisit() const override;
        void SetSpaceObjectID(unsigned newSpaceObjectID) override;
        void SetSpaceObjectVisit(unsigned char newVisit) override;
    };

    // The objects of one system and the system they belong to (Universe.cpp).
    extern std::vector<Universe::SystemObject> g_SystemObjectPool;
    extern const CSystem* g_SystemObjectPoolOwner;
    bool LoadSystemObjectPool(const char* relFile);
}
