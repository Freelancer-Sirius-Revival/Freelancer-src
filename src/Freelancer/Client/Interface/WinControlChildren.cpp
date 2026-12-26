// The WinControl::Create* functions, which build the child controls.
//
// Retail: freelancer.exe, class WinControl.

#include "WinControl.h"

#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/RichTextEditWin.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextEdit.h"
#include "WinFactory.h"
#include "Interface/Controls/WireControls.h"

// Some classes read a payload in Create, the others get their settings from Init.

// Retail: 0x005a0c90
CNNButtonControl* CWinControl::CreateButtonControl(
    ButtonControlFlags flags, const char* name, const char* meshPath, const char* mesh2,
    const char* soundName, const char* keyCommandName, const Vector* position,
    const char* hardpoint, const Vector* halfExtents, int toolTipIDs, int toolTip2IDs,
    int commandID)
{
    CNNButtonControl* const button = WinCreate<CNNButtonControl>(name, this);
    if (button != nullptr)
    {
        button->Init(flags, meshPath, mesh2, soundName, keyCommandName, position, hardpoint,
                     halfExtents, toolTipIDs, toolTip2IDs, commandID);
    }
    return button;
}

// Retail: 0x005a0d00
CWireButtonControl* CWinControl::CreateWireButtonControl(
    WireControlFlags flags, const char* name, const char* soundName, const Vector* position,
    const Vector* halfExtents, int toolTipIDs, int commandID, int edgeMask)
{
    CWireButtonControl* const wire = WinCreate<CWireButtonControl>(name, this);
    if (wire != nullptr)
    {
        wire->Init(flags, soundName, position, halfExtents, toolTipIDs, commandID,
                   (unsigned)edgeMask);
    }
    return wire;
}

// Retail: 0x005a0d60
CWireStaticControl* CWinControl::CreateWireStaticControl(
    WireControlFlags flags, const char* name, const Vector* position, const Vector* halfExtents,
    int toolTipIDs, int edgeMask)
{
    CWireStaticControl* const wire = WinCreate<CWireStaticControl>(name, this);
    if (wire != nullptr)
        wire->Init(flags, position, halfExtents, toolTipIDs, (unsigned)edgeMask);
    return wire;
}

// Retail: 0x005a0db0
CNNStaticControl* CWinControl::CreateStaticControl(
    StaticControlFlags flags, const char* name, const char* meshPath, const Vector* position,
    const char* hardpoint, const Vector* halfExtents, const Vector* startYpr, int forceRadius,
    int rotationSpeed)
{
    CNNStaticControl* const nnStaticControl = WinCreate<CNNStaticControl>(name, this);
    if (nnStaticControl != nullptr)
    {
        nnStaticControl->Init(flags, meshPath, position, hardpoint, halfExtents, startYpr,
                              forceRadius, rotationSpeed);
    }
    return nnStaticControl;
}

// Retail: 0x005a0e30
CNNTextControl* CWinControl::CreateTextControl(const char* name, const char* styleName,
                                             const Vector* position, const char* hardpoint,
                                             float width, float height, unsigned ids,
                                             int justification, int textToolTipIDs, bool topLeftAnchor)
{
    CNNTextControl* const text = WinCreate<CNNTextControl>(name, this);
    if (text != nullptr)
    {
        text->Init(styleName, position, hardpoint, width, height, ids, justification, textToolTipIDs,
                   topLeftAnchor);
    }
    return text;
}

CUIScroll* CWinControl::CreateScrollOfClass(const char* className, const char* name,
                                          const Vector* position, float width, float height,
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
CUIScroll* CWinControl::CreateUIScroll(const char* name, const Vector* position, float width,
                                     float height, int minimum, int maximum, int page,
                                     bool horizontal)
{
    return CreateScrollOfClass("UIScroll", name, position, width, height, minimum, maximum, page,
                               horizontal);
}

// Retail: 0x005a1870
CUIScroll* CWinControl::CreateUICycle(const char* name, const Vector* position, float width,
                                    float height, int minimum, int maximum, int page,
                                    bool horizontal)
{
    return CreateScrollOfClass("UICycle", name, position, width, height, minimum, maximum, page,
                               horizontal);
}

// Retail: 0x005a10e0
CRichTextWin* CWinControl::CreateRichTextWin(const char* name, float width, float height,
                                           const Vector* attachOffset, bool autoScrollbar)
{
    CRichTextWin* const text = WinCreate<CRichTextWin>(name, this);
    text->SetNormSize(width, height);
    text->SetAttachOffset(attachOffset);
    text->SetAutoScrollbar(autoScrollbar);
    return text;
}

// Retail: 0x005a1900
CRichTextEditWin* CWinControl::CreateUITextEdit(const char* name, const Vector* attachOffset,
                                              float width, float height, wchar_t* caption)
{
    UIPayloadText payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.CaptionUTF16 = caption;
    CRichTextEditWin* const edit = WinCreate<CUITextEdit>(name, this, &payload);
    if (edit != nullptr)
        edit->SetAttachOffset(attachOffset);
    return edit;
}

// Retail: 0x005a1950
CRichTextWireButtonControl* CWinControl::CreateRichTextWireButtonControl(
    WireControlFlags flags, const char* name, const char* soundName, const Vector* position,
    const Vector* halfExtents, int toolTipIDs, unsigned captionIDs, int commandID, int edgeMask)
{
    CRichTextWireButtonControl* const wire =
        WinCreate<CRichTextWireButtonControl>(name, this);
    if (wire != nullptr)
    {
        wire->Init(flags, soundName, position, halfExtents, toolTipIDs, captionIDs, commandID,
                   (unsigned)edgeMask);
    }
    return wire;
}

// Retail: 0x005a0e90
CNNEditControl* CWinControl::CreateEditControl(const char* name, const char* styleName,
                                             const Vector* position, const char* hardpoint,
                                             float width, float height, unsigned ids,
                                             int justification, int textToolTipIDs)
{
    CNNEditControl* const edit = WinCreate<CNNEditControl>(name, this);
    if (edit != nullptr)
    {
        edit->Init(styleName, position, hardpoint, width, height, ids, justification, textToolTipIDs,
                   TEXT_ANCHOR_CENTER);
    }
    return edit;
}

// Retail: 0x005a0fb0
CNNToggleButtonControl* CWinControl::CreateToggleButtonControl(
    ButtonControlFlags flags, const char* name, const char* meshPath, const char* altMeshPath,
    const char* soundName, const char* keyCommandName, const Vector* position,
    const char* hardpoint, const Vector* halfExtents, int toolTipIDs, int toolTip2IDs)
{
    CNNToggleButtonControl* const toggle =
        WinCreate<CNNToggleButtonControl>(name, this);
    if (toggle != nullptr)
    {
        toggle->Init(flags, meshPath, altMeshPath, soundName, keyCommandName, position, hardpoint,
                     halfExtents, toolTipIDs, toolTip2IDs);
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
