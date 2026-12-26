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

    double GetImmersion(const Vector& point) const override;
    SpaceZoneID GetID() const override;
    StarSystemID GetSystem() const override;
    const Transform& GetTransform() const override;
    const Vector& GetPos() const override;
    const Matrix& GetOrientation() const override;
    unsigned GetShape() const override;
    unsigned long GetProperties() const override;
    const Vector& GetFogColor() const override;
    Vector GetSize() const override;
    long GetMeshHandle() const override;
    float GetRadius() const override;
    bool InZone(const Vector& point, float margin) const override;
    bool InZoneXZ(const Vector& point, float margin) const override;
    double GetDistance(const Vector& point) const override;
    double GetRadiusAlong(const Vector& direction) const override;
    Vector GetSurfacePoint(const Vector& point) const override;
    double ClassifyPoint(const Vector& point) const override;
    bool Intersect(const Vector& start, const Vector& end, Vector& outHit) const override;
    float GetEdgeFraction() const override;
    bool HasPhysicalEffect() const override;
    float GetDragModifier() const override;
    float GetDamage() const override;
    float GetInterference() const override;
    int GetPopulationCount() const override;
    bool GetPopulationEntry(int index, ReputationGroupID& outID, float& outWeight) const override;
    const WeightedVector<ReputationGroupID>& GetPopulation() const override;
    bool HasPathLabel() const override;
    IDString GetMusic() const override;
    bool GetSpacedust(const char*& outSpacedust, int& outMaxParticles) const override;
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
    CZone(const CZone& other) = default;

    // The point in the frame of the zone.
    Vector ToLocal(const Vector& point) const;
    // The frame of the zone with half of the size.
    ZoneFrame HalfSizeFrame() const;
    double ClassifyBox(const Vector& point) const;
};
