// Buttons of the HUD that spin while the mouse is over them.
//
// Retail: freelancer.exe, classes WinButton and HUD_Button.

#pragma once

#include "HUD.h"
#include "Interface/Controls/WinObject.h"
#include "X86Math/X86Math.h"

#include <stddef.h>

struct CWinButton : public CWinObject
{
    CWinButton();

    // The mouse is over the screen rectangle of the mesh. The ray is not used.
    bool HitTest(Vector const* ray) override;
    // Sets the position of the rest pose.
    void SetPosition(Vector const* newPosition) override;
    // Sets the orientation of the rest pose.
    void SetOrientation(Matrix const* newOrientation) override;
    void Update() override;
    void Draw() override;
    void MouseOver(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;

    // Moves the button without a change of the rest pose.
    void SetTransform(Transform const& newTransform);

protected:
    Transform m_RestPose;
    bool m_Hover;

private:
    float m_SpinAngle;
};

// Left, top, right and bottom in pixels. False without a mesh or when it lies outside of the
// camera.
bool WinButtonProjectedRect(CClientMeshHolder const* holder, float* outRect4);

struct CHUD_Button : public CWinButton, public CHUDItem
{
    explicit CHUD_Button(INIReader& reader);
    ~CHUD_Button() override;

    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

private:
    FixedString<32> m_Action;          // action: radio, status, zoom, navmap or toggle_manuevers
    int m_CommandID;
};

class CHUD_ButtonFactory : public CHUDItemFactory
{
public:
    explicit CHUD_ButtonFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    CHUDItem* Create(INIReader& reader) override;
};
