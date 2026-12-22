// The tunnel that the player's ship flies through during a jump. Loaded from the file gate_tunnels
// of [Data]; JumpShipEffect controls it.

#pragma once

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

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
    // Empty, with the range 0 to 1.
    GateTunnelCurve();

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
    float m_Minimum;
    float m_Maximum;
};

// [layer]
struct GateTunnelLayer
{
    TextureRef Texture;  // texture, a shape of g_EffectShapeDB
    Vector Color;        // color
    float NearAlpha;      // near_alpha
    float FarAlpha;       // far_alpha
    float RadiusFactor;   // radius_factor
    float UOffset;        // u_offset
    float VOffset;        // v_offset
    float Du;             // du, per second
    float Dv;             // dv, per second
    float VScale;         // v_scale

    GateTunnelLayer();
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
    void EmitLayer(float t0, float t1, GateTunnelLayer* layer, int layerIndex);
    void RebuildPath(int shift);
    void RebuildColorOffsets(int shift);

private:
    IDString m_ID;                  // nickname
    int m_LayerCount;
    GateTunnelLayer m_Layers[2];
    bool m_WriteDepthBuffer;          // write_depth_buffer
    int m_NumSplineControlPoints;    // num_spline_control_points
    float m_XRange;                  // x_range, metres
    float m_YRange;                  // y_range, metres
    float m_ZRange;                  // z_range, metres
    float m_MinRadius;               // min_radius, metres
    float m_MaxRadius;               // max_radius, metres
    float m_FarRadiusFactor;         // far_radius_factor
    float m_MinSpeed;                // min_speed, share of the path per second
    float m_MaxSpeed;                // max_speed, share of the path per second
    float m_TimeToMaxSpeed;          // time_to_max_speed, seconds
    float m_NumTSteps;               // num_t_steps, rings along the path; Draw makes it negative
                                     // for a moment
    float m_NumSSteps;               // num_s_steps, corners of a ring
    float m_MinRotation;             // min_rotation, radians
    float m_MaxRotation;             // max_rotation, radians
    Vector m_MinRGB;                // min_rgb
    Vector m_MaxRGB;                // max_rgb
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
    CClientShipGameobj* m_Ship;
    float m_SpeedClock;
    float m_Phase;                   // where the ship is on the path, 0 to 1
    Vector m_ShipPosition;
    Matrix m_ShipOrientation;
    GateTunnelState m_State;
    CGameLight* m_Light;
    Vector m_LightDirection;

    // In the world.
    Vector PointOnPath(float t) const;
    // In the world, with the length 1.
    Vector PathDirection(float from, float to) const;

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

// The loaded tunnels. Owns them.
struct GateTunnelList : std::vector<CGateTunnel*>
{
    GateTunnelList() = default;
    GateTunnelList(GateTunnelList const&) = delete;
    GateTunnelList& operator=(GateTunnelList const&) = delete;
    ~GateTunnelList();
};
extern GateTunnelList g_GateTunnels;

// Null for an unknown tunnel, with a warning.
CGateTunnel* GateTunnelFind(IDString const* id);

void GateTunnelsClear();
