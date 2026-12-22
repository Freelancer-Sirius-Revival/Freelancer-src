// The NeuroNet and HUD mesh that only draws: frames, gauges, cargo bars and the menu "bImg"
// plates. It can rotate, render into a window of its own and be coloured by properties.
//
// Retail: freelancer.exe, Client\Interface\StaticControl.cpp, class StaticControl.

#pragma once

// Built by the "StaticControl" WinFactory and directly by CWinControl::CreateStaticControl.

#include "Space/Cameras/SpaceCamera.h"
#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

class CNNStaticControl : public CWinControl
{
public:
    CNNStaticControl();
    ~CNNStaticControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    // data is the INIReader positioned on this control's section
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // m_ForceRadius / m_RotationSpeed arrive as ints and are stored as floats.
    void Init(char const* newMeshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, bool newNoZEnable, bool newZClear,
              bool newNoMeshRender, bool newNoWireRender,
              bool newNoColoring, bool newRenderToWindow,
              bool newNoClearRender, int newForceRadius, int newRotationSpeed,
              bool newEnableRotation, Vector const* newStartYpr);

    void SetUseColours(bool value) { m_UseColours = value; }
    // The mesh / wire colour bytes, RGBA in order.
    void SetMeshColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_MeshColour = {r, g, b, a};
    }
    void SetWireColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_WireColour = {r, g, b, a};
    }

private:
    // The current angles in radians; the instance's orientation is the parent's turned by
    // these three (SetOrientation).
    float m_CurRoll;
    float m_CurPitch;
    float m_CurYaw;
    // "starting_yaw_pitch_roll" as x yaw, y pitch, z roll; Update snaps the current angles
    // back to these while rotation is off.
    Vector m_StartYpr;
    bool m_NoMeshRender;
    bool m_NoWireRender;
    bool m_NoColoring;
    // The original has a byte here that the constructor zeroes and WIN_PROP_LIT sets to param2 !=
    // 0; nothing reads it.
    bool m_UseColours;    // draw in m_MeshColour / m_WireColour (STATIC_PROP_COLOURS)
    bool m_EnableRotation;
    // The original has a byte here that the constructor sets to 1 and Init and the INI key
    // no_clear_render set; nothing reads it.
    bool m_RenderToWindow;
    bool m_ZClear;
    CSpaceCamera m_Camera;         // the render-to-window camera
    ColorRGBA8 m_MeshColour;
    ColorRGBA8 m_WireColour;
    float m_ForceRadius;           // the draw scale is m_ForceRadius / the instance's radius
    float m_RotationSpeed;         // radians per second added to the yaw while rotation is on

private:
    // The pixel rectangle (left, top, right, bottom) of the box of HalfExtents around centre.
    // False when a corner lies outside the render surface.
    bool ProjectWindowRect(Vector const& centre, int (&outRect)[4]) const;
    // The mesh pass in colour, scaled by scale.
    void DrawMesh(CSpaceCamera* viewCamera, ColorRGBA8 const& colour, float scale);

    CNNStaticControl(CNNStaticControl const&) = delete;
    CNNStaticControl& operator=(CNNStaticControl const&) = delete;
};
