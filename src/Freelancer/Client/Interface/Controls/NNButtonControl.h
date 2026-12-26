// CNNButtonControl, a button with a mesh or an icon that posts a command of the key map or tells
// its parent, and its variants with two states and with rich text.
//
// Retail: freelancer.exe, class ButtonControl.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string>

struct ButtonMontageTile;

class CNNButtonControl : public CWinControl
{
public:
    static constexpr const char* FACTORY_NAME = "ButtonControl";

    CNNButtonControl();
    ~CNNButtonControl() override;

    void SetPosition(const Vector* newPosition) override;
    void SetOrientation(const Matrix* newOrientation) override;
    // data is the INIReader at the section of the control, or null.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(const Vector* ray) override;
    void MouseLeave(const Vector* ray) override;
    bool MouseEvent(const Win3DMouseEvent* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Posts the command. Without one it sends WIN_NOTIFY_CLICK to the parent.
    virtual void Activate();

    void Init(ButtonControlFlags flags, const char* newMeshPath, const char* newMesh2,
              const char* newSoundName, const char* keyCommandName, const Vector* newOffset,
              const char* hardpoint, const Vector* newHalfExtents, int newToolTipIDs,
              int newToolTip2IDs, int newCommandID);

    void SetNoMeshRender(bool value) { SetProperty(BUTTON_PROP_NO_MESH_RENDER, value, 0); }
    void SetUseColour(bool value) { m_UseColour = value; }
    void SetColour(const ColorRGBA8& colour) { m_Colour = colour; }

    bool Selected;
    bool Hovered;
    bool Pressed;                    // and the mouse is over the button
    bool Clickable;                  // otherwise it ignores the mouse buttons
    bool LitWhilePressed;            // yellow while pressed
    bool PulseWhileHovered;

protected:
    int m_ToolTip2IDs;               // "tooltip2": tool tip of the second state, only for toggle buttons
    bool m_Highlighted;     // see SetHighlighted
    bool m_HoldsMouse;      // pressed
    bool m_DoubleClicked;   // the press was a double click
    bool m_ActionButton;    // ini key "action_button"
    bool m_NoColorChange;   // ini key "no_color_change": drawn white
    bool m_NoMeshRender;    // ini key "no_mesh_render"
    bool m_DrawInactive;    // draw it in grey when it is not active
    bool m_Spin;            // turns while the mouse is over it
    bool m_Blink;
    bool m_BlinkPhase;
    bool m_UseColour;       // draw in m_Colour
    bool m_Glow;
public:
    ButtonMontageTile* MontageTile;  // found by the mesh path; null = none
protected:
    float m_SpinAngle;
    float m_SpinSpeed;               // degrees per second
    float m_BlinkTimer;
    unsigned long m_GlowARGB;        // ARGB colour of the glow in the last Draw, 0 = none
    int m_CommandID;                 // posted by Activate; 0 = none
    std::string m_Mesh2;
    std::string m_SoundName;         // "button_sound"
    ColorRGBA8 m_Colour;
    int m_UISoundSlot;               // of m_SoundName

private:
    // Turns the mesh for this frame.
    void UpdateSpin();

    CNNButtonControl(const CNNButtonControl&) = delete;
    CNNButtonControl& operator=(const CNNButtonControl&) = delete;
};

// A button with a second state that has its own mesh ("mesh2"), tool tip ("tooltip2") and sound.
//
// Retail: freelancer.exe, class ToggleButtonControl.
class CNNToggleButtonControl : public CNNButtonControl
{
public:
    static constexpr const char* FACTORY_NAME = "ToggleButtonControl";

    CNNToggleButtonControl();
    ~CNNToggleButtonControl() override;

    void SetPosition(const Vector* newPosition) override;
    void SetOrientation(const Matrix* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(const Win3DMouseEvent* event) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;
    void Activate() override;

    // newMesh2 can be null.
    void Init(ButtonControlFlags flags, const char* newMeshPath, const char* newMesh2,
              const char* newSoundName, const char* keyCommandName, const Vector* newOffset,
              const char* hardpoint, const Vector* newHalfExtents, int newToolTipIDs,
              int newToolTip2IDs);

    const CClientMeshHolder& GetToggleMesh() const { return m_ToggleMesh; }
    CClientMeshHolder& GetToggleMesh() { return m_ToggleMesh; }

private:
    // Mesh of the second state.
    CClientMeshHolder m_ToggleMesh;
    bool m_SecondState;
    std::string m_SoundState0;
    std::string m_SoundState1;
    int m_UISoundSlotState0;
    int m_UISoundSlotState1;

private:
    // Puts the second mesh in the place of the first.
    void PlaceToggleMesh();

    CNNToggleButtonControl(const CNNToggleButtonControl&) = delete;
    CNNToggleButtonControl& operator=(const CNNToggleButtonControl&) = delete;
};

// The class "RichTextButtonControl" of the ini files. It does the same as CNNButtonControl.
//
// Retail: freelancer.exe, class RichTextButtonControl.
class CNNRichTextButtonControl : public CNNButtonControl
{
public:
    static constexpr const char* FACTORY_NAME = "RichTextButtonControl";

    CNNRichTextButtonControl() {}

private:
    CNNRichTextButtonControl(const CNNRichTextButtonControl&) = delete;
    CNNRichTextButtonControl& operator=(const CNNRichTextButtonControl&) = delete;
};

// Compared without case. Both ids are 0 for an unknown name.
void ButtonKeyCommandLookup(const char* keyName, int* outCommandID, int* outToolTipIDs);
