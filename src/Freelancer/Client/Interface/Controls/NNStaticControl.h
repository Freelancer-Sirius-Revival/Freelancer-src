// CNNStaticControl, a mesh without a function: frames, gauges, backgrounds of the menus. It can
// turn, have its own colours and be drawn with its own camera.
//
// Retail: freelancer.exe, Client\Interface\StaticControl.cpp, class StaticControl.

#pragma once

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
    // data is the INIReader at the section of the control, or null.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    void Init(char const* newMeshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, bool newNoZEnable, bool newZClear,
              bool newNoMeshRender, bool newNoWireRender,
              bool newNoColoring, bool newRenderToWindow,
              bool newNoClearRender, int newForceRadius, int newRotationSpeed,
              bool newEnableRotation, Vector const* newStartYpr);

    void SetUseColours(bool value) { m_UseColours = value; }
    void SetMeshColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_MeshColour = {r, g, b, a};
    }
    void SetWireColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_WireColour = {r, g, b, a};
    }

private:
    // Angles of the mesh in radians, relative to the control.
    float m_CurRoll;
    float m_CurPitch;
    float m_CurYaw;
    // "starting_yaw_pitch_roll" as yaw, pitch, roll: the angles while the rotation is off.
    Vector m_StartYpr;
    bool m_NoMeshRender;
    bool m_NoWireRender;
    bool m_NoColoring;
    bool m_UseColours;    // use the two colours below
    bool m_EnableRotation;
    bool m_RenderToWindow;
    bool m_ZClear;
    CSpaceCamera m_Camera;         // for m_RenderToWindow
    ColorRGBA8 m_MeshColour;
    ColorRGBA8 m_WireColour;
    float m_ForceRadius;           // draws the mesh with this radius; 0 = its own size
    float m_RotationSpeed;         // of the yaw, in radians per second

private:
    // Turns the mesh by m_RotationSpeed, or back to its start angles.
    void UpdateRotation();
    // The pixel rectangle (left, top, right, bottom) of the box HalfExtents around centre. False
    // when a corner is outside the screen.
    bool ProjectWindowRect(Vector const& centre, int (&outRect)[4]) const;
    void DrawMesh(CSpaceCamera* viewCamera, ColorRGBA8 const& colour, float scale);

    CNNStaticControl(CNNStaticControl const&) = delete;
    CNNStaticControl& operator=(CNNStaticControl const&) = delete;
};
