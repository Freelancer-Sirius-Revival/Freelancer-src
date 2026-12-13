// Declaration of IVP_SurfaceManager_Polygon: the surface manager of every polygon (IVP_POLYGON)
// real object, answering the IVP_SurfaceManager queries from one compiled IVP_Compact_Surface.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceManager_Polygon.

#pragma once

// IVP_SurfaceManager_Polygon -- the surface manager of every polygon (IVP_POLYGON) real
// object: it answers the IVP_SurfaceManager queries from one compiled IVP_Compact_Surface.
//
// The constructor is inlined at every site in the original. PhySys::CPhySurfaceManager
// derives from it, adding an owner pointer and overriding get_all_ledges_within_radius,
// get_all_terminal_ledges, insert_all_ledges_hitting_ray and the destructor; PhySys calls
// the base implementations of those three methods directly.

#include <cstdint>
#include "ivp_surface_manager.h"

class IVP_Compact_Surface;

#pragma pack(push, 4)

class IVP_SurfaceManager_Polygon : public IVP_SurfaceManager
{
public:
    // Inlined in the original (see above): stores the surface.
    explicit IVP_SurfaceManager_Polygon(const IVP_Compact_Surface* CompactSurface);

    // Only restores the vptr.
    ~IVP_SurfaceManager_Polygon() override;

    // The root's ledge when the root is terminal, otherwise the root's
    // hull ledge if it has one, otherwise null.
    IVP_Compact_Ledge* get_single_convex() override;

    // Copies IVP_Compact_Surface::mass_center (3 floats) to OutVec3.
    float* get_mass_center(float* OutVec3) override;

    // CenterPoint points to an IVP_U_Point in object space.
    void get_radius_and_radius_dev_to_given_center(void* CenterPoint, float* OutRadius, float* OutRadiusDev) override;

    // Copies the surface's three rotation_inertia components to OutInertia.
    void get_rotation_inertia(void* OutInertia) override;

    // Center3 is in object space. A null RootLedgePtr starts at the surface root.
    // Otherwise search both children of the supplied ledge. The other pair is unused.
    void get_all_ledges_within_radius(const float* Center3, float Radius, void* RootLedgePtr,
                                      void* OtherObject, void* OtherSingleLedge,
                                      IVP_SurfaceManager_OutList* OutList) override;

    // Every terminal ledge of the surface (IVP_Compact_Ledge_Solver::get_all_ledges).
    void get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList) override;

    void insert_all_ledges_hitting_ray(IVP_Ray_Solver* RaySolver, IVP_Real_Object* Object) override;

    int32_t get_type() override;

    const IVP_Compact_Surface* compact_surface;
};

#pragma pack(pop)
