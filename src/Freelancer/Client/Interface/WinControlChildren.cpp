// The WinControl::Create* functions, which build the child controls.
//
// Retail: freelancer.exe, class WinControl.

#include "WinControl.h"

#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/UIPage/UIScroll.h"
#include "WinFactory.h"
#include "Interface/Controls/WireControls.h"

// Some classes read a payload in Create, the others get their settings from Init.

// Retail: 0x005a0c90
CNNButtonControl* CWinControl::CreateButtonControl(
    ButtonControlFlags flags, char const* name, char const* meshPath, char const* mesh2,
    char const* soundName, char const* keyCommandName, Vector const* position,
    char const* hardpoint, Vector const* halfExtents, int toolTipIDs, int toolTip2IDs,
    int commandID)
{
    CNNButtonControl* const button =
        static_cast<CNNButtonControl*>(WinFactoryCreate(name, "ButtonControl", this, nullptr));
    if (button != nullptr)
    {
        button->Init(meshPath, mesh2, soundName, keyCommandName, position, hardpoint, halfExtents,
                     (flags & BUTTON_FLAG_NO_MESH_RENDER) != 0, (flags & BUTTON_FLAG_ACTION) != 0,
                     (flags & BUTTON_FLAG_NO_COLOR_CHANGE) != 0,
                     (flags & BUTTON_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, toolTip2IDs, commandID);
    }
    return button;
}

// Retail: 0x005a0d00
CWireButtonControl* CWinControl::CreateWireButtonControl(
    WireControlFlags flags, char const* name, char const* soundName, Vector const* position,
    Vector const* halfExtents, int toolTipIDs, int commandID, int edgeMask)
{
    CWireButtonControl* const wire =
        static_cast<CWireButtonControl*>(WinFactoryCreate(name, "WireButtonControl", this, nullptr));
    if (wire != nullptr)
    {
        wire->Init(soundName, position, halfExtents, (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                   (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, commandID, (unsigned)edgeMask);
    }
    return wire;
}

// Retail: 0x005a0d60
CWireStaticControl* CWinControl::CreateWireStaticControl(
    WireControlFlags flags, char const* name, Vector const* position, Vector const* halfExtents,
    int toolTipIDs, int edgeMask)
{
    CWireStaticControl* const wire =
        static_cast<CWireStaticControl*>(WinFactoryCreate(name, "WireStaticControl", this, nullptr));
    if (wire != nullptr)
    {
        wire->Init(position, halfExtents, (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                   (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, (unsigned)edgeMask);
    }
    return wire;
}

// Retail: 0x005a0db0
CNNStaticControl* CWinControl::CreateStaticControl(
    StaticControlFlags flags, char const* name, char const* meshPath, Vector const* position,
    char const* hardpoint, Vector const* halfExtents, Vector const* startYpr, int forceRadius,
    int rotationSpeed)
{
    CNNStaticControl* const nnStaticControl =
        static_cast<CNNStaticControl*>(WinFactoryCreate(name, "StaticControl", this, nullptr));
    if (nnStaticControl != nullptr)
    {
        nnStaticControl->Init(
            meshPath, position, hardpoint, halfExtents, (flags & STATIC_FLAG_NO_Z_ENABLE) != 0,
            (flags & STATIC_FLAG_Z_CLEAR) != 0, (flags & STATIC_FLAG_NO_MESH_RENDER) != 0,
            (flags & STATIC_FLAG_NO_WIRE_RENDER) != 0, (flags & STATIC_FLAG_NO_COLORING) != 0,
            (flags & STATIC_FLAG_RENDER_TO_WINDOW) != 0, (flags & STATIC_FLAG_NO_CLEAR_RENDER) != 0,
            forceRadius, rotationSpeed, (flags & STATIC_FLAG_ENABLE_ROTATION) != 0, startYpr);
    }
    return nnStaticControl;
}

// Retail: 0x005a0e30
CNNTextControl* CWinControl::CreateTextControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs, bool topLeftAnchor)
{
    CNNTextControl* const text =
        static_cast<CNNTextControl*>(WinFactoryCreate(name, "TextControl", this, nullptr));
    if (text != nullptr)
    {
        text->Init(styleName, position, hardpoint, width, height, fontScale, ids, justification, textToolTipIDs,
                   topLeftAnchor);
    }
    return text;
}

CUIScroll* CWinControl::CreateScrollOfClass(char const* className, char const* name,
                                          Vector const* position, float width, float height,
                                          int minimum, int maximum, int page, bool horizontal)
{
    UIPayloadScrollCycle payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.RangeMin = (float)minimum;
    payload.RangeMax = (float)maximum;
    payload.Page = (float)page;
    payload.Step = 1.0f;
    payload.Horizontal = horizontal;
    CUIScroll* const scroll = static_cast<CUIScroll*>(WinFactoryCreate(name, className, this, &payload));
    if (scroll != nullptr)
    {
        scroll->SetScrollOffset(position);
        scroll->SetValue(0.0f);
        scroll->SetHorizontal(horizontal);
    }
    return scroll;
}

// Retail: 0x005a17e0
CUIScroll* CWinControl::CreateUIScroll(char const* name, Vector const* position, float width,
                                     float height, int minimum, int maximum, int page,
                                     bool horizontal)
{
    return CreateScrollOfClass("UIScroll", name, position, width, height, minimum, maximum, page,
                               horizontal);
}

// Retail: 0x005a1870
CUIScroll* CWinControl::CreateUICycle(char const* name, Vector const* position, float width,
                                    float height, int minimum, int maximum, int page,
                                    bool horizontal)
{
    return CreateScrollOfClass("UICycle", name, position, width, height, minimum, maximum, page,
                               horizontal);
}

// Retail: 0x005a10e0
CRichTextWin* CWinControl::CreateRichTextWin(char const* name, float width, float height,
                                           Vector const* attachOffset, bool autoScrollbar)
{
    CRichTextWin* const text =
        static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", this, nullptr));
    text->SetNormSize(width, height);
    text->SetAttachOffset(attachOffset);
    text->SetAutoScrollbar(autoScrollbar);
    return text;
}

// Retail: 0x005a1900
CRichTextEditWin* CWinControl::CreateUITextEdit(char const* name, Vector const* attachOffset,
                                              float width, float height, wchar_t* caption)
{
    UIPayloadText payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.CaptionUTF16 = caption;
    CRichTextEditWin* const edit =
        static_cast<CRichTextEditWin*>(WinFactoryCreate(name, "UITextEdit", this, &payload));
    if (edit != nullptr)
        edit->SetAttachOffset(attachOffset);
    return edit;
}

// Retail: 0x005a1950
CRichTextWireButtonControl* CWinControl::CreateRichTextWireButtonControl(
    WireControlFlags flags, char const* name, char const* soundName, Vector const* position,
    Vector const* halfExtents, int toolTipIDs, unsigned captionIDs, int commandID, int edgeMask)
{
    CRichTextWireButtonControl* const wire = static_cast<CRichTextWireButtonControl*>(
        WinFactoryCreate(name, "RichTextWireButtonControl", this, nullptr));
    if (wire != nullptr)
    {
        wire->Init(soundName, position, halfExtents, (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                   (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, captionIDs, commandID,
                   (unsigned)edgeMask);
    }
    return wire;
}

// Retail: 0x005a0e90
CNNEditControl* CWinControl::CreateEditControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs)
{
    CWin3D* const created = WinFactoryCreate(name, "EditControl", this, nullptr);
    if (created != nullptr)
    {
        CNNEditControl* const edit = static_cast<CNNEditControl*>(created);
        edit->Init(styleName, position, hardpoint, width, height, fontScale, ids, justification, textToolTipIDs,
                   TEXT_ANCHOR_CENTER);
    }
    return static_cast<CNNEditControl*>(created);
}

// Retail: 0x005a0fb0
CNNToggleButtonControl* CWinControl::CreateToggleButtonControl(
    ButtonControlFlags flags, char const* name, char const* meshPath, char const* altMeshPath,
    char const* soundName, char const* keyCommandName, Vector const* position,
    char const* hardpoint, Vector const* halfExtents, int toolTipIDs, int toolTip2IDs)
{
    CNNToggleButtonControl* const toggle = static_cast<CNNToggleButtonControl*>(
        WinFactoryCreate(name, "ToggleButtonControl", this, nullptr));
    if (toggle != nullptr)
    {
        toggle->Init(meshPath, altMeshPath, soundName, keyCommandName, position, hardpoint,
                     halfExtents, (flags & BUTTON_FLAG_NO_MESH_RENDER) != 0,
                     (flags & BUTTON_FLAG_ACTION) != 0, (flags & BUTTON_FLAG_NO_COLOR_CHANGE) != 0,
                     (flags & BUTTON_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, toolTip2IDs);
    }
    return toggle;
}

// Without a bounding box halfExtents stays as it is.
// Retail: 0x005a1340
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder)
{
    ClientMeshAABB box;
    if (!holder->QueryAABB(&box))
        return false;
    *halfExtents = {box.Values[0], box.Values[2], 0.0f};
    return true;
}
