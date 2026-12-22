// The rear-view camera: ctor, ini loader and per-frame update. The other slots are shared with
// the other cockpit cameras (see RearViewCamera.h).
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera).

#include "RearViewCamera.h"

#include "FirstPersonCamera.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include <string.h>

// Retail: 0x0051ad30
CRearViewCamera::CRearViewCamera()
    : m_ViewPosition{0.0f, 5.0f, 20.0f}
{
}

// Retail: 0x0051ad70
const char* RearViewCameraGetName()
{
    return "RearView";
}

// Turn the view around before applying shake so the position follows the shaken orientation.
// Retail: 0x0051b0d0
void CRearViewCamera::Update(float deltaSeconds)
{
    CSpaceCamera* const space = SpaceCameraOf(this);

    // Only with a watched client ship (CObject::CLASS_SHIP); CHUDCamera's update runs either way.
    if (GameCameraWatchedShip(this) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(this);

        // The ship's orientation turned by half a turn.
        Matrix orientation = MultiplyMatrices(object->GetTransform().rotation, RotationY(PI_FLOAT));

        ApplyShake(&orientation);

        // The view position through the shaken orientation.
        space->WorldXform.rotation = orientation;
        space->WorldXform.translation =
            object->GetPosition() + RotateVector(orientation, m_ViewPosition);
        space->MarkViewDirty();
    }

    CHUDCamera::Update(deltaSeconds);
}

// Retail: 0x0051ad80
bool CRearViewCamera::Load(const char* cockpitINIPath)
{
    // An obsolete [RearView] section warns but does not fail the load.
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: rearview camera file not found '%s'\n",
              __FILE__, __LINE__, cockpitINIPath);
        ok = false;
    }

    while (reader.ReadHeader())
    {
        // [RearView] is recognised only to warn about it; no key is read from it.
        if (reader.IsHeader("RearView"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [RearView] is obsolete in file %s\n",
                  __FILE__, __LINE__, cockpitINIPath);
            continue;
        }

        if (!reader.IsHeader("RearViewCamera"))
            continue;

        while (reader.ReadValue())
        {
            if (!reader.IsValue("view_position"))
                continue;

            m_ViewPosition = reader.GetVector();
        }
    }

    return ok;
}

char const* CRearViewCamera::GetName()
{
    return RearViewCameraGetName();
}

void CRearViewCamera::Deactivate()
{
    DerivedDeactivate();
}

void CRearViewCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    DrawSceneAndHUD(layerFlags, param2);
}
