// The tunnel that the player's ship flies through during a jump. Loaded from the file gate_tunnels
// of [Data]; JumpShipEffect controls it.

#pragma once

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

#include <memory>
#include <vector>

class CClientShipGameobj;
class INIReader;
struct CGameLight;
struct CSpaceCamera;

// One segment of a curve: c3 t^3 + c2 t^2 + c1 t + c0.
struct GateTunnelCoeff
{
    float c0;
    float c1;
    float c2;
    float c3;

    // t is 0 to 1 within the segment.
    double Eval(double t) const;
};

// A natural cubic spline through the n + 1 values y. out gets n segments.
void GateTunnelSolveSpline(float const* y, int n, std::vector<GateTunnelCoeff>* out);

// A curve through random values.
struct GateTunnelCurve
{
    // t is 0 to 1 over the whole curve.
    double Sample(float t) const;

    // New values between minimum and maximum. The first zeroHead and the last zeroTail values are
    // 0.
    void Randomize(int count, float minimum, float maximum, int zeroHead, int zeroTail);

    // Moves the last shift values to the front and draws the others again. Does nothing with fewer
    // than SCROLL_SHIFT values. The result is not used.
    double Scroll(int shift);

    // stride is the number of floats from one value to the next.
    void SetFromSamples(int count, float const* source, int stride);

    float GetMinimum() const { return m_Minimum; }
    float GetMaximum() const { return m_Maximum; }
    void SetRange(float minimum, float maximum)
    {
        m_Minimum = minimum;
        m_Maximum = maximum;
    }

private:
    std::vector<float> m_Samples;
    std::vector<GateTunnelCoeff> m_Coeffs;
    float m_Minimum = 0.0f;
    float m_Maximum = 1.0f;
};

// [layer]
struct GateTunnelLayer
{
    TextureRef Texture;  // texture, a shape of g_EffectShapeDB
    Vector Color = {0.5f, 0.5f, 0.5f}; // color
    float NearAlpha = 1.0f;             // near_alpha
    float FarAlpha = 0.0f;              // far_alpha
    float RadiusFactor = 1.0f;          // radius_factor
    float UOffset = 0.0f;               // u_offset
    float VOffset = 0.0f;               // v_offset
    float Du = 0.09f;                   // du, per second
    float Dv = 0.07f;                   // dv, per second
    float VScale = 10.0f;               // v_scale
};

// The part of the jump. Set by JumpShipEffect.
enum GateTunnelState : int
{
    GATE_TUNNEL_STATE_IDLE = 0,       // not drawn
    GATE_TUNNEL_STATE_JUMP_OUT = 1,   // at the gate, with new curves
    GATE_TUNNEL_STATE_IN_TUNNEL = 2,  // the ship flies through the tunnel
    GATE_TUNNEL_STATE_JUMP_IN = 3,    // the ship still flies, the light of the tunnel is gone
};

struct CGateTunnel
{
    CGateTunnel();
    virtual ~CGateTunnel();
    // Called by SetState.
    virtual void EnterIdleState();
    virtual void EnterJumpOutState();
    virtual void EnterInTunnelState();
    virtual void EnterJumpInState();

    CGateTunnel(CGateTunnel const&) = delete;
    CGateTunnel& operator=(CGateTunnel const&) = delete;

    void SetState(GateTunnelState newState);
    void Update(float dt);
    void Draw(CSpaceCamera* camera);
    // A frame along the path at t: left, up and forward in the columns. Left and up are not
    // normalized.
    void BuildFrame(Transform* out, float t) const;
    // The part of the path from t0 to t1, relative to the ship.
    void EmitLayer(float t0, float t1, GateTunnelLayer const* layer, int layerIndex);
    void RebuildPath(int shift);
    void RebuildColorOffsets(int shift);
    // New values for all curves.
    void RebuildCurves();

private:
    IDString m_ID;                  // nickname
    int m_LayerCount = 0;
    GateTunnelLayer m_Layers[2];
    bool m_WriteDepthBuffer = true;    // write_depth_buffer
    int m_NumSplineControlPoints = 11; // num_spline_control_points
    float m_XRange = 0.0f;             // x_range, metres
    float m_YRange = 0.0f;             // y_range, metres
    float m_ZRange = 0.0f;             // z_range, metres
    float m_MinRadius = 50.0f;         // min_radius, metres
    float m_MaxRadius = 50.0f;         // max_radius, metres
    float m_FarRadiusFactor = 1.0f;    // far_radius_factor
    float m_MinSpeed = 3.0e-5f;        // min_speed, share of the path per second
    float m_MaxSpeed = 0.06f;          // max_speed, share of the path per second
    float m_TimeToMaxSpeed = 8.0f;     // time_to_max_speed, seconds
    float m_NumTSteps = 200.0f;        // num_t_steps, rings along the path; Draw makes it negative
                                       // for a moment
    float m_NumSSteps = 12.0f;         // num_s_steps, corners of a ring
    float m_MinRotation = -PI_FLOAT;   // min_rotation, radians
    float m_MaxRotation = PI_FLOAT;    // max_rotation, radians
    Vector m_MinRGB = {0.0f, 0.0f, 0.0f}; // min_rgb
    Vector m_MaxRGB = {0.0f, 0.0f, 0.0f}; // max_rgb
    GateTunnelCurve m_PathX;
    GateTunnelCurve m_PathY;
    GateTunnelCurve m_PathZ;
    GateTunnelCurve m_Radius;
    GateTunnelCurve m_Rotation;     // not used by the draw code
    GateTunnelCurve m_Brightness;   // a factor for the colour of a layer
    GateTunnelCurve m_ColorOffsetR;
    GateTunnelCurve m_ColorOffsetG;
    // See CB-016.
    GateTunnelCurve m_ColorOffsetB;
    Transform m_Frame;               // the gate in the world
    CClientShipGameobj* m_Ship = nullptr;
    float m_SpeedClock = 0.0f;
    float m_Phase = 0.0f;            // where the ship is on the path, 0 to 1
    Vector m_ShipPosition = {0.0f, 0.0f, 0.0f};
    Matrix m_ShipOrientation = {};
    GateTunnelState m_State = GATE_TUNNEL_STATE_IDLE;
    CGameLight* m_Light = nullptr;
    Vector m_LightDirection = {0.0f, 1.0f, 0.0f};

    // In the world.
    Vector PointOnPath(float t) const;
    // In the world, with the length 1.
    Vector PathDirection(float from, float to) const;

    void ReleaseLight();

    // The steps of Update.
    void MoveShipAlongPath(float dt);
    void FlickerLight();

    // The sections of LoadINI.
    void ReadTunnelSection(INIReader& reader);
    void ReadLayerSection(INIReader& reader);

public:
    void SetShip(CClientShipGameobj* ship);

    // Reads the sections [gate_tunnel] and [layer].
    static void LoadINI(char const* path);

    IDString const& GetID() const { return m_ID; }
    void SetFrame(Transform const& frame) { m_Frame = frame; }
    CGameLight* GetLight() const { return m_Light; }
};

// Null for an unknown tunnel, with a warning.
CGateTunnel* GateTunnelFind(IDString const* id);

// Deletes the tunnels of LoadINI.
void GateTunnelsClear();
