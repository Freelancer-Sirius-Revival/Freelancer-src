// The objects for MARKER entities.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#include "ThornMarker.h"

#include <cstdint>
#include <cstring>

// Retail: 0x00453690
CThornMarker::CThornMarker(Csys const& scriptFrame, GFScript* owner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc)
{
    m_World.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_World.Orient);
}

// Retail: 0x004537d0
Genresult DACOM_API CThornMarker::SetTransform(const Transform* transform)
{
    m_World.Pos = GetFrame().TransFromFrame(transform->translation);
    m_World.Orient = GetFrame().TransFromFrame(transform->rotation);
    return GR_OK;
}

// Retail: 0x004538b0
Genresult DACOM_API CThornMarker::GetTransform(Transform* outTransform)
{
    Vector const localPos = GetFrame().TransToFrame(m_World.Pos);
    outTransform->translation = localPos;
    Matrix const localOrient = GetFrame().TransToFrame(m_World.Orient);
    outTransform->rotation = localOrient;
    return GR_OK;
}

// Retail: 0x00453750
Genresult DACOM_API CThornMarker::SetPosition(const Vector* position)
{
    m_World.Pos = GetFrame().TransFromFrame(*position);
    return GR_OK;
}

// Retail: 0x00453790
Genresult DACOM_API CThornMarker::SetOrientation(const Matrix* orient)
{
    m_World.Orient = GetFrame().TransFromFrame(*orient);
    return GR_OK;
}

// Retail: 0x00453830
Genresult DACOM_API CThornMarker::GetPosition(Vector* outPosition)
{
    Vector const local = GetFrame().TransToFrame(m_World.Pos);
    *outPosition = local;
    return GR_OK;
}

// Retail: 0x00453870
Genresult DACOM_API CThornMarker::GetOrientation(Matrix* outOrient)
{
    Matrix const local = GetFrame().TransToFrame(m_World.Orient);
    *outOrient = local;
    return GR_OK;
}

// Retail: 0x00450870
InstanceIndex CThornMarker::GetEngineInstance() const
{
    return INVALID_INSTANCE_INDEX;
}

// Retail: 0x00453910
CThornMarkerReference::CThornMarkerReference(Csys const& scriptFrame, GFScript* owner,
                                             ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, owner, desc)
{
}
