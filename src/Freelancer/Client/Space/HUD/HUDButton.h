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
    bool HitTest(const Vector* ray) override;
    // Sets the position of the rest pose.
    void SetPosition(const Vector* newPosition) override;
    // Sets the orientation of the rest pose.
    void SetOrientation(const Matrix* newOrientation) override;
    void Update() override;
    void Draw() override;
    void MouseOver(const Vector* ray) override;
    void MouseLeave(const Vector* ray) override;

    // Moves the button without a change of the rest pose.
    void SetTransform(const Transform& newTransform);

protected:
    Transform m_RestPose;
    bool m_Hover;

private:
    float m_SpinAngle;
};

// Left, top, right and bottom in pixels. False without a mesh or when it lies outside of the
// camera.
bool WinButtonProjectedRect(const CClientMeshHolder* holder, float* outRect4);

struct CHUD_Button : public CWinButton, public CHUDItem
{
    explicit CHUD_Button(INIReader& reader);
    ~CHUD_Button() override;

    void Update() override;
    void Draw() override;
    bool MouseEvent(const Win3DMouseEvent* event) override;

private:
    FixedString<32> m_Action;          // action: radio, status, zoom, navmap or toggle_manuevers
    int m_CommandID;
};

class CHUD_ButtonFactory : public CHUDItemFactory
{
public:
    explicit CHUD_ButtonFactory(const char* sectionName) : CHUDItemFactory(sectionName) {}
    CHUDItem* Create(INIReader& reader) override;
};
