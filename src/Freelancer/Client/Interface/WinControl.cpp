// CWinControl.
//
// Retail: freelancer.exe, class WinControl.

#include "WinControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"

#include "Common/INIReader.h"
#include "Core/GameOptions.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "WinFactory.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <string.h>

namespace
{
    void SetInstancePositionAndUpdate(InstanceIndex instance, Vector* position)
    {
        DALib::g_Engine->SetInstancePosition(instance, position);
        DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
    }
} // namespace

// Retail: 0x0059f860
CWinControl::CWinControl()
{
    m_MeshHolder.Construct();
    m_MeshHolder.GetInstanceColor().Ambient.a = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.b = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.g = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.r = 1.0f;
    m_MeshHolder.GetInstanceColor().DiffuseAlpha = 1.0f;
    m_MeshHolder.SetAnimOrArchIndex(-1);

    MatrixSetIdentity(m_AttachXform.rotation);
    m_AttachXform.translation.z = 0.0f;
    m_AttachXform.translation.y = 0.0f;
    m_AttachXform.translation.x = 0.0f;

    Offset = {0.0f, 0.0f, 0.0f};
    HalfExtents = {0.0f, 0.0f, 0.0f};

    m_Captured = false;
    m_NoZEnable = false;
    m_ToolTipIDs = 0;
    m_UserData = 0;
    m_OwnerData = nullptr;
    m_PositionFlags = (unsigned char)(m_PositionFlags | WIN_POSITION_ADD_OFFSET);
    m_IdentityHitOrientation = true;
    m_HitOffset = {0.0f, 0.0f, 0.0f};
    m_Attached = false;
    m_MeshPath[0] = '\0';
    m_HardpointName[0] = '\0';
}

// Retail: 0x0059fa50
CWinControl::~CWinControl()
{
    if (m_Captured)
    {
        m_Captured = false;
        CWin3D::RemoveCapture(this);
    }
    m_MeshHolder.ReleaseWithAnim();

    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        child->Destroy();
        delete child;
        child = m_ChildHead;
    }

    HideAndDeactivate();
    CWin3D::Unregister(this);

}

// Retail: 0x0043d950
CWinControl* CWinControl::AsWinControl()
{
    return this;
}

// Retail: 0x005a0340
bool CWinControl::HitTest(Vector const* ray)
{
    Transform xform;
    MatrixSetIdentity(xform.rotation);
    if (m_MeshHolder.HasInstance())
    {
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
    }
    else
    {
        xform.translation.x = Placement.translation.x + Offset.x;
        xform.translation.y = Placement.translation.y + Offset.y;
        xform.translation.z = Placement.translation.z + Offset.z;
    }
    xform.translation.x = xform.translation.x + m_HitOffset.x;
    xform.translation.y = xform.translation.y + m_HitOffset.y;
    xform.translation.z = xform.translation.z + m_HitOffset.z;
    if (m_IdentityHitOrientation)
        MatrixSetIdentity(xform.rotation);

    bool const hit = Win3DRayHitsAABBHalfExtents(&HalfExtents, &xform, ray);
    if (!hit)
        return hit;

    // The parent can suppress the tool tip.
    TellParent(WIN_NOTIFY_HOVER);
    if (m_ToolTipIDs == 0 || TellParent(WIN_NOTIFY_TOOL_TIP) != 0)
        return hit;

    if (HasFlag(WIN3D_ACTIVE) && HasFlag(WIN3D_VISIBLE))
        ShowToolTip();
    return hit;
}

// The children get the position without the offset.
// Retail: 0x005a0880
void CWinControl::SetPosition(Vector const* newPosition)
{
    Placement.translation = *newPosition;
    if (m_MeshHolder.EngineInstance != INVALID_INSTANCE_INDEX)
    {
        Vector placed;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            placed.x = Offset.x + Placement.translation.x;
            placed.y = Placement.translation.y + Offset.y;
            placed.z = Placement.translation.z + Offset.z;
        }
        else
        {
            placed = Placement.translation;
        }
        SetInstancePositionAndUpdate(m_MeshHolder.EngineInstance, &placed);
    }

    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->SetPosition(&Placement.translation);
}

// Retail: 0x005a0950
void CWinControl::SetOrientation(Matrix const* newOrientation)
{
    Placement.rotation = *newOrientation;
    if (m_MeshHolder.HasInstance())
    {
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance,
                                              const_cast<Matrix*>(newOrientation));
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
    }
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->SetOrientation(newOrientation);
}

// The destructor of a child takes it out of the list.
// Retail: 0x0059fb60
void CWinControl::Destroy()
{
    m_MeshHolder.ReleaseWithAnim();
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        child->Destroy();
        delete child;
        child = m_ChildHead;
    }
    HideAndDeactivate();
    CWin3D::Unregister(this);
}

// Retail: 0x005a0760
void CWinControl::Draw()
{
    // Decomp-only: some owners draw their children without the loop of Win3D, so the shift is set
    // here.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    DrawStaticMesh();
    DrawChildren();
    PostDraw();
}

// Retail: 0x005a06a0
void CWinControl::DrawStaticMesh()
{
    if (GetGameOption(GAME_OPT_DRAW_STATIC_CONTROLS) == 0 || !m_MeshHolder.HasInstance())
        return;

    Win3DDisable(WIN3D_DEPTH_TEST);
    m_MeshHolder.SetColor(g_HUDChromeColorRGBA);
    m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), false, 1.0f, 0);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

// Retail: 0x005a0c30
void CWinControl::SetHiddenWithChildren(bool hide)
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const asControl = child->AsWinControl();
        if (asControl != nullptr)
        {
            asControl->SetVisible(!hide);
        }
    }
    if (hide)
        HideAndDeactivate();
    else
        ShowAndActivate();
}

// Retail: 0x005a0650
bool CWinControl::MouseEvent(Win3DMouseEvent const* event)
{
    if (m_Captured && event->Button == WIN3D_MOUSE_LEFT)
        return true;
    Vector ray;
    return HitTest(Win3DGetMouseRay(&ray));
}

// Retail: 0x005a0840
bool CWinControl::ProcessMessage(unsigned msg, unsigned /*param2*/, unsigned /*param3*/)
{
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->Placement.translation);
        ShowAndActivate();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        HideAndDeactivate();
        return true;
    }
    return false;
}

// Retail: 0x0053aaa0
void CWinControl::DataViewSlot0(unsigned /*param1*/, unsigned /*param2*/)
{
}

// Retail: 0x0053e4a0
void CWinControl::DataViewSlot1(unsigned /*param1*/)
{
}

// Retail: 0x0059fd10
void CWinControl::LoadINI(char const* path)
{
    INIReader ini;
    if (!ini.Open(path, false) || !ini.FindHeader("BaseFrame") || !ini.IsHeader("BaseFrame"))
        return;

    while (ini.ReadValue())
    {
        if (ini.IsValue("behavior"))
            continue;
        if (ini.IsValue("mesh"))
        {
            SetMesh(ini.GetValueString(), nullptr);
            continue;
        }
        if (ini.IsValue("offset"))
        {
            Offset = ini.GetVector();
            if (!m_MeshHolder.HasInstance())
                continue;

            Vector placed;
            placed.z = Offset.z + Placement.translation.z;
            placed.y = Offset.y + Placement.translation.y;
            placed.x = Offset.x + Placement.translation.x;
            SetInstancePositionAndUpdate(m_MeshHolder.EngineInstance, &placed);
            continue;
        }
        if (ini.IsValue("subcontrol"))
            continue;
        if (ini.IsValue("mouse_size"))
        {
            HalfExtents = ini.GetVector();
            continue;
        }
        if (ini.IsValue("no_z_enable"))
        {
            m_NoZEnable = ini.GetValueFloat(0) != 0.0;
            continue;
        }
        if (ini.IsValue("z_order"))
        {
            DrawLayer = (unsigned)(int)ini.GetValueFloat(0);
            continue;
        }
        if (ini.IsValue("tooltip"))
            m_ToolTipIDs = (int)ini.GetValueFloat(0);
    }

    // A name keeps at most 31 characters anyway.
    while (ini.ReadHeader())
    {
        char sectionName[0x100];
        strncpy(sectionName, ini.GetHeaderPtr(), sizeof(sectionName) - 1);
        sectionName[sizeof(sectionName) - 1] = '\0';
        while (ini.ReadValue())
        {
            if (ini.IsValue("class_name"))
            {
                WinFactoryCreate(sectionName, ini.GetValueString(), this, &ini);
                break;
            }
        }
    }
}

// Retail: 0x0053e4a0
void CWinControl::SaveINI(FILE* /*File*/)
{
}

// Retail: 0x005a0250
void CWinControl::SetOffset(float x, float y, float z)
{
    Vector delta;
    delta.x = x - Offset.x;
    delta.y = y - Offset.y;
    delta.z = z - Offset.z;
    Offset = {x, y, z};
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const childControl = child->AsWinControl();
        if (childControl != nullptr)
            childControl->AddAttachOffset(&delta);
    }
    if (m_Parent != nullptr)
        SetPosition(&m_Parent->Placement.translation);
    else
        SetPosition(&Placement.translation);
}

// Retail: 0x005a0300
void CWinControl::CaptureMouse()
{
    if (m_Captured)
        return;
    m_Captured = true;
    CWin3D::PushCapture(this);
}

// Retail: 0x005a0320
void CWinControl::ReleaseMouse()
{
    if (!m_Captured)
        return;
    m_Captured = false;
    CWin3D::RemoveCapture(this);
}

// Retail: 0x005a0530
void CWinControl::ShowToolTip()
{
    // The address of the control identifies the tool tip.
    ToolTipHoverInfo info;
    info.AuxField = 0;
    info.Live = false;
    info.IDs = (int)reinterpret_cast<intptr_t>(this);
    info.IDsAlt = m_ToolTipIDs;
    NNToolTipFeedHover(&info);
}

// Retail: 0x005a09d0
void CWinControl::RefreshAttachment()
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const childControl = child->AsWinControl();
        if (childControl != nullptr)
            childControl->RefreshAttachment();
    }
    if (m_Parent != nullptr)
    {
        MatrixSetIdentity(m_AttachXform.rotation);
        m_AttachXform.translation.z = 0.0f;
        m_AttachXform.translation.y = 0.0f;
        m_AttachXform.translation.x = 0.0f;
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr)
            m_Attached = parentControl->GetHardpointTransform(m_HardpointName, &m_AttachXform);
    }
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->Placement.translation);
}

// On failure outXform is the offset of the control without a rotation.
// Retail: 0x005a0a70
bool CWinControl::GetHardpointTransform(char const* name, Transform* outXform)
{
    if (m_MeshHolder.HasInstance())
    {
        const ArchetypeIndex archetype = DALib::g_Engine->GetInstanceArchetype(m_MeshHolder.EngineInstance);
        DALib::g_Engine->ReleaseHandle(archetype);
        NameKey key;
        key.Name = name;
        key.CRC = DACOM_CRC::GetCRC32(name);
        HardpointInfo hardpoint;
        if (DALib::g_Hardpoint->GetHardpoint(archetype, &key, &hardpoint))
        {
            Transform local;
            local.rotation = hardpoint.Orient;
            local.translation = hardpoint.Position;
            *outXform = local;
            outXform->translation.x = Offset.x + outXform->translation.x;
            outXform->translation.y = Offset.y + outXform->translation.y;
            outXform->translation.z = Offset.z + outXform->translation.z;
            return true;
        }
    }
    MatrixSetIdentity(outXform->rotation);
    outXform->translation.z = 0.0f;
    outXform->translation.y = 0.0f;
    outXform->translation.x = 0.0f;
    outXform->translation.x = Offset.x + outXform->translation.x;
    outXform->translation.y = Offset.y + outXform->translation.y;
    outXform->translation.z = Offset.z + outXform->translation.z;
    return false;
}

// Retail: 0x005a0bc0
CWinControl* CWinControl::FindChild(char const* childName)
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (strcmp(child->GetName(), childName) == 0)
            return child->AsWinControl();
    }
    return nullptr;
}

// Does nothing when the control already shows path, also for another materialPath.
// Retail: 0x0059fbd0
void CWinControl::SetMesh(char const* path, char const* materialPath)
{
    if (m_MeshHolder.EngineInstance != INVALID_INSTANCE_INDEX && _stricmp(m_MeshPath, path) == 0)
        return;
    if (strlen(path) >= sizeof(m_MeshPath))
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the mesh path of control %s has more than %d characters: %s\n",
                __FILE__, __LINE__, GetName(), (int)sizeof(m_MeshPath) - 1, path);
        return;
    }
    strcpy(m_MeshPath, path);
    m_MeshHolder.ReleaseWithAnim();
    if (path[0] != '\0')
        m_MeshHolder.LoadFromPath(path, materialPath, false);
    if (m_MeshHolder.EngineInstance != INVALID_INSTANCE_INDEX)
    {
        Transform xform;
        MatrixSetIdentity(xform.rotation);
        xform.translation.x = Offset.x + Placement.translation.x;
        xform.translation.y = Offset.y + Placement.translation.y;
        xform.translation.z = Offset.z + Placement.translation.z;
        DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.EngineInstance, &xform);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
    }
    RefreshAttachment();
}

// Retail: 0x00401e90
void CWinControl::PostDraw()
{
}

// Retail: 0x005a1670
void CWinControl::GetAttachOrientation(Matrix* outOrientation)
{
    if (m_Parent != nullptr && m_Attached && m_Parent->AsWinControl() != nullptr)
    {
        *outOrientation = m_AttachXform.rotation;
        return;
    }
    Matrix identity;
    MatrixSetIdentity(identity);
    *outOrientation = identity;
}

// Retail: 0x005a1750
void CWinControl::GetAttachPosition(Vector* outPosition)
{
    if (m_Parent != nullptr && m_Attached && m_Parent->AsWinControl() != nullptr)
    {
        *outPosition = m_AttachXform.translation;
        return;
    }
    *outPosition = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x005a13c0
intptr_t CWinControl::SetProperty(int msg, uintptr_t param2, uintptr_t /*param3*/)
{
    switch (msg)
    {
    case WIN_PROP_HIDE:
        if (param2 == 1)
            HideAndDeactivate();
        else
            ShowAndActivate();
        return 1;
    case WIN_PROP_DISABLE:
        Flags = (unsigned char)((Flags & ~WIN3D_ACTIVE) | (param2 == 0 ? 1 : 0));
        return 1;
    case WIN_PROP_TOOL_TIP:
        m_ToolTipIDs = (int)param2;
        return 1;
    case WIN_PROP_OFFSET:
    {
        Offset = *reinterpret_cast<Vector const*>(param2);
        if (m_MeshHolder.EngineInstance == INVALID_INSTANCE_INDEX)
            return 0;

        Vector placed;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            placed.x = Offset.x + Placement.translation.x;
            placed.y = Offset.y + Placement.translation.y;
            placed.z = Offset.z + Placement.translation.z;
        }
        else
        {
            placed = Placement.translation;
        }
        SetInstancePositionAndUpdate(m_MeshHolder.EngineInstance, &placed);
        return 0;
    }
    case WIN_PROP_ORIENTATION:
        if (m_MeshHolder.EngineInstance != INVALID_INSTANCE_INDEX)
        {
            Transform xform;
            xform.rotation = *reinterpret_cast<Matrix const*>(param2);
            xform.translation.x = Placement.translation.x + Offset.x;
            xform.translation.y = Placement.translation.y + Offset.y;
            xform.translation.z = Placement.translation.z + Offset.z;
            DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.EngineInstance, &xform);
            DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
        }
        return 1;
    case WIN_PROP_GET_INSTANCE:
        return (intptr_t)m_MeshHolder.EngineInstance;
    default:
        return 0;
    }
}

intptr_t CWinControl::TellParent(int notification, uintptr_t value)
{
    CWinControl* const parentControl = m_Parent != nullptr ? m_Parent->AsWinControl() : nullptr;
    if (parentControl == nullptr)
        return 0;
    return parentControl->SetProperty(notification, reinterpret_cast<uintptr_t>(this), value);
}

bool CWinControl::IsMouseHeldElsewhere() const
{
    if (m_Parent == nullptr || !Win3DAnyCaptured())
        return false;
    CWinControl* const parentControl = m_Parent->AsWinControl();
    return parentControl != nullptr && !parentControl->IsCaptured();
}

void CWinControl::PlaceAtOffset(Vector const& offset)
{
    SetOffset(offset.x, offset.y, offset.z);
    SetPosition(&Placement.translation);
}

// Retail: 0x005a1380
void CWinControl::AddAttachOffset(Vector const* delta)
{
    m_AttachXform.translation.x = m_AttachXform.translation.x + delta->x;
    m_AttachXform.translation.y = delta->y + m_AttachXform.translation.y;
    m_AttachXform.translation.z = delta->z + m_AttachXform.translation.z;
}

// Retail: 0x00585090
bool CWinControl::NameEquals(char const* otherName)
{
    return strcmp(GetName(), otherName) == 0;
}

CWinfactory<CWinControl> g_WinControlFactory("WinControl");
