// CUIWinDeform: the character in a page file (UIWinDeform), drawn with a camera of its own.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

#include "Common/Graphics/EngineCharacter.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"

#include <string>

class CUIWinDeform : public CWin3D
{
public:
    CUIWinDeform();
    ~CUIWinDeform() override;

    void SetPosition(const Vector* newPosition) override;
    void SetTransform(const Transform* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;
    void Update() override;
    void Draw() override;

    // Without a costume of this name there is no character.
    void SetCostume(const char* name);

    EngineCharacterBody Body;
    CSpaceCamera Camera;
    float Width;
    float Height;
    float PoseZ;
    float PoseHeight;

private:
    // Turned to the viewer, at the depth PoseZ and with the height PoseHeight.
    void PoseBody();

    CUIWinDeform(const CUIWinDeform&) = delete;
    CUIWinDeform& operator=(const CUIWinDeform&) = delete;
};
