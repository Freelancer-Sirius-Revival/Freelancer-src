// The objects for the MARKER entities of a Thorn script.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#pragma once

// A CThornMarker is a pose in world space that the script sets and reads relative to its frame. A
// CThornMarkerReference forwards to a marker of another script.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

struct CThornMarker : CThornComponent
{
    CThornMarker(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    InstanceIndex GetEngineInstance() const override;

private:
    Csys m_World; // in world space
};

struct CThornMarkerReference : CThornReference
{
    // The caller sets the target.
    CThornMarkerReference(const Csys& scriptFrame, GFScript* owner,
                          const ThornEntitySnap* desc);

};
