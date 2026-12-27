// CZone, a zone of a star system.
//
// Retail: Common.dll, struct ZONE.

#pragma once

#include "Common/Geometry.h"
#include "Common/Universe.h"

class INIReader;

struct CZone : Universe::IZone  // retail: ZONE
{
    CZone();
    // Takes the mesh handle and the loot record from other.
    CZone(CZone&& other);
    ~CZone();

    double GetImmersion(Vector const& point) const override;
    SpaceZoneID GetID() const override;
    StarSystemID GetSystem() const override;
    Transform const& GetTransform() const override;
    Vector const& GetPos() const override;
    Matrix const& GetOrientation() const override;
    unsigned GetShape() const override;
    unsigned long GetProperties() const override;
    Vector const& GetFogColor() const override;
    Vector GetSize() const override;
    long GetMeshHandle() const override;
    float GetRadius() const override;
    bool InZone(Vector const& point, float margin) const override;
    bool InZoneXZ(Vector const& point, float margin) const override;
    double GetDistance(Vector const& point) const override;
    double GetRadiusAlong(Vector const& direction) const override;
    Vector GetSurfacePoint(Vector const& point) const override;
    double ClassifyPoint(Vector const& point) const override;
    bool Intersect(Vector const& start, Vector const& end, Vector& outHit) const override;
    float GetEdgeFraction() const override;
    bool HasPhysicalEffect() const override;
    float GetDragModifier() const override;
    float GetDamage() const override;
    float GetInterference() const override;
    int GetPopulationCount() const override;
    bool GetPopulationEntry(int index, ReputationGroupID& outID, float& outWeight) const override;
    WeightedVector<ReputationGroupID> const& GetPopulation() const override;
    bool HasPathLabel() const override;
    IDString GetMusic() const override;
    bool GetSpacedust(char const*& outSpacedust, int& outMaxParticles) const override;
    CmnAsteroid::LootableZoneEntry* GetLootableInfo() const override;
    unsigned char GetVisit() const override;
    int GetName() const override;
    int GetIDsInfo() const override;
    void SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry) override;
    void SetVisit(unsigned char newVisit) override;

    // The keys of a [Zone]. SystemID is not set.
    void ReadZoneValues(INIReader& reader);

private:
    // A copy would release the mesh handle and the loot record a second time.
    CZone(CZone const& other) = default;

    // The point in the frame of the zone.
    Vector ToLocal(Vector const& point) const;
    // The frame of the zone with half of the size.
    ZoneFrame HalfSizeFrame() const;
    double ClassifyBox(Vector const& point) const;
};
