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

// CNNButtonControl::m_ButtonBits.
enum ButtonBits : unsigned char
{
    BUTTON_HOVERED = 0x01,          // the mouse is over the button
    BUTTON_FOCUSED = 0x02,          // between WIN_NOTIFY_HIGHLIGHT and WIN_NOTIFY_UNHIGHLIGHT
    BUTTON_LIT_WHILE_PRESSED = 0x04,  // pressed, and the mouse is over the button
    BUTTON_ACTION = 0x08,           // ini key "action_button"
    BUTTON_CAPTURED = 0x10,         // pressed; the button holds the mouse
    BUTTON_NO_COLOR_CHANGE = 0x20,    // ini key "no_color_change": drawn white
    BUTTON_SELECTED = 0x40,
    BUTTON_DOUBLE_CLICK = 0x80       // the press was a double click
};

// CNNButtonControl::m_ButtonOptionBits.
enum ButtonOptionBits : unsigned char
{
    BUTTON_NO_MESH_RENDER = 0x01,      // ini key "no_mesh_render"
    BUTTON_ENABLED = 0x02,
    BUTTON_LIGHT_WHILE_PRESSED = 0x04, // yellow while pressed
    BUTTON_PULSE_WHEN_HOVERED = 0x08,
    BUTTON_DRAW_WHILE_INACTIVE = 0x10
};

class CNNButtonControl : public CWinControl
{
public:
    CNNButtonControl();
    ~CNNButtonControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    // data is the INIReader at the section of the control, or null.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // Posts the command, if there is one, and sends WIN_NOTIFY_CLICK to the parent.
    virtual void Activate();

    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, bool noMeshRender,
              bool actionButton, bool noColorChange,
              bool newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
              int newCommandID);

    // For owners that set the state without SetProperty.
    unsigned char GetButtonBits() const { return m_ButtonBits; }
    void SetButtonBits(unsigned char value) { m_ButtonBits = value; }
    unsigned char GetButtonOptionBits() const { return m_ButtonOptionBits; }
    void SetButtonOptionBits(unsigned char value) { m_ButtonOptionBits = value; }
    void SetNoMeshRender(bool value) { SetProperty(BUTTON_PROP_NO_MESH_RENDER, value, 0); }
    void SetUseColour(bool value) { m_UseColour = value; }
    void SetColour(ColorRGBA8 const& colour) { m_Colour = colour; }

protected:
    int m_ToolTip2IDs;               // "tooltip2": tool tip of the second state, only for toggle buttons
    unsigned char m_ButtonBits;      // ButtonBits
    unsigned char m_ButtonOptionBits; // ButtonOptionBits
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

    CNNButtonControl(CNNButtonControl const&) = delete;
    CNNButtonControl& operator=(CNNButtonControl const&) = delete;
};

// A button with a second state that has its own mesh ("mesh2"), tool tip ("tooltip2") and sound.
//
// Retail: freelancer.exe, class ToggleButtonControl.
class CNNToggleButtonControl : public CNNButtonControl
{
public:
    CNNToggleButtonControl();
    ~CNNToggleButtonControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;
    void Activate() override;

    // newMesh2 can be null.
    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, bool noMeshRender,
              bool actionButton, bool noColorChange,
              bool newNoZEnable, int newToolTipIDs, int newToolTip2IDs);

    CClientMeshHolder const& GetToggleMesh() const { return m_ToggleMesh; }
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

    CNNToggleButtonControl(CNNToggleButtonControl const&) = delete;
    CNNToggleButtonControl& operator=(CNNToggleButtonControl const&) = delete;
};

// The class "RichTextButtonControl" of the ini files. It does the same as CNNButtonControl.
//
// Retail: freelancer.exe, class RichTextButtonControl.
class CNNRichTextButtonControl : public CNNButtonControl
{
public:
    CNNRichTextButtonControl() {}

private:
    CNNRichTextButtonControl(CNNRichTextButtonControl const&) = delete;
    CNNRichTextButtonControl& operator=(CNNRichTextButtonControl const&) = delete;
};

// Compared without case. Both ids are 0 for an unknown name.
void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs);
