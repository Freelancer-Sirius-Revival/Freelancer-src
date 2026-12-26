// The objects for MARKER entities.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#include "ThornMarker.h"

#include <cstdint>
#include <cstring>

// Retail: 0x00453690
CThornMarker::CThornMarker(const Csys& scriptFrame, GFScript* owner,
                           const ThornEntitySnap* desc)
    : CThornComponent(scriptFrame, owner, desc)
{
    m_World.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_World.Orient);
}

// Retail: 0x004537d0
Genresult DACOM_API CThornMarker::SetTransform(const Transform* transform12)
{
    m_World.Pos = GetFrame().TransFromFrame(transform12->translation);
    m_World.Orient = GetFrame().TransFromFrame(transform12->rotation);
    return GR_OK;
}

// Retail: 0x004538b0
Genresult DACOM_API CThornMarker::GetTransform(Transform* outTransform12)
{
    const Vector localPos = GetFrame().TransToFrame(m_World.Pos);
    outTransform12->translation = localPos;
    const Matrix localOrient = GetFrame().TransToFrame(m_World.Orient);
    outTransform12->rotation = localOrient;
    return GR_OK;
}

// Retail: 0x00453750
Genresult DACOM_API CThornMarker::SetPosition(const Vector* position)
{
    m_World.Pos = GetFrame().TransFromFrame(*position);
    return GR_OK;
}

// Retail: 0x00453790
Genresult DACOM_API CThornMarker::SetOrientation(const Matrix* orient9)
{
    m_World.Orient = GetFrame().TransFromFrame(*orient9);
    return GR_OK;
}

// Retail: 0x00453830
Genresult DACOM_API CThornMarker::GetPosition(Vector* outPosition)
{
    const Vector local = GetFrame().TransToFrame(m_World.Pos);
    *outPosition = local;
    return GR_OK;
}

// Retail: 0x00453870
Genresult DACOM_API CThornMarker::GetOrientation(Matrix* outOrient9)
{
    const Matrix local = GetFrame().TransToFrame(m_World.Orient);
    *outOrient9 = local;
    return GR_OK;
}

// Retail: 0x00450870
InstanceIndex CThornMarker::GetEngineInstance() const
{
    return INVALID_INSTANCE_INDEX;
}

// Retail: 0x00453910
CThornMarkerReference::CThornMarkerReference(const Csys& scriptFrame, GFScript* owner,
                                             const ThornEntitySnap* desc)
    : CThornReference(scriptFrame, owner, desc)
{
}
