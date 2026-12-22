// The tunnel of a jump: its curves, the file and the drawing.

#include "GateTunnel.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Object.h"
#include "Common/INIReader.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>
#include "Common/ColorRGB.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"

namespace
{
    float const RAND_UNIT = 1.0f / RAND_MAX;
    float const RAND_HALF_UNIT = 1.0f / (RAND_MAX + 1);
    float const INV255 = 1.0f / 255.0f;
    // The distance to the second point of BuildFrame.
    float const FRAME_EPS = 5e-6f;

    // The ship moves back before it reaches the last SCROLL_HEAD + SCROLL_PAD segments.
    int const SCROLL_HEAD = 3;
    int const SCROLL_TAIL = 3;
    int const SCROLL_PAD = 1;
    // How many values are kept when a curve goes on. This many are needed.
    int const SCROLL_SHIFT = SCROLL_HEAD + SCROLL_PAD + SCROLL_TAIL + 1;
    // The tunnel starts straight and in the middle.
    int const PATH_ZEROED_HEAD = 3;
    double const PATH_Z_START = 5.0;
    float const BRIGHTNESS_MIN = 0.5f;
    float const BRIGHTNESS_MAX = 1.0f;
    // The light of the tunnel: its range, and the part of its direction that is not random.
    float const LIGHT_RANGE = 500000.0f;
    float const LIGHT_DIR_Y = -5.0f;
    // The part of the path that is drawn, relative to the ship.
    float const LAYER_WINDOW_AHEAD = 0.1f;
    float const LAYER_WINDOW_BEHIND = -0.01f;
    float const LIGHT_DIR_WEIGHT = 6.0f;
    // The ship looks at the point of the path this far ahead.
    float const SHIP_LOOK_AHEAD = 0.02f;
    // The distance between two rings grows by this factor from ring to ring.
    float const STEP_GROWTH = 1.1f;
    float const ALPHA_BIAS = 0.05f;

    float RandomInRange(float minimum, float maximum)
    {
        return (float)((double)rand() * RAND_UNIT * ((double)maximum - minimum) + minimum);
    }

    // Every component is between -1 and 1.
    Vector RandomInCube()
    {
        Vector v;
        v.x = (float)rand() * RAND_HALF_UNIT * 2.0f - 1.0f;
        v.y = (float)rand() * RAND_HALF_UNIT * 2.0f - 1.0f;
        v.z = (float)rand() * RAND_HALF_UNIT * 2.0f - 1.0f;
        return v;
    }

    // Three values from 0 to 255.
    Vector ReadByteColor(INIReader& reader)
    {
        return Vector{(float)reader.GetValueInt(0), (float)reader.GetValueInt(1),
                      (float)reader.GetValueInt(2)} * INV255;
    }
} // namespace

GateTunnelList g_GateTunnels;

// Retail: 0x004fe0f0
GateTunnelList::~GateTunnelList()
{
    for (size_t index = 0; index < size(); ++index)
    {
        CGateTunnel* const tunnel = (*this)[index];
        delete tunnel;
    }
}

// Retail: 0x00501c40
double GateTunnelCoeff::Eval(double t) const
{
    return ((t * c3 + c2) * t + c1) * t + c0;
}

// Retail: 0x005018a0
void GateTunnelSolveSpline(float const* y, int n, std::vector<GateTunnelCoeff>* out)
{
    out->clear();

    std::vector<float> gammaStore((size_t)(n + 1), 0.0f);
    std::vector<float> deltaStore((size_t)(n + 1), 0.0f);
    std::vector<float> tangentStore((size_t)(n + 1), 0.0f);
    float* const gamma = gammaStore.data();
    float* const delta = deltaStore.data();
    float* const d = tangentStore.data();

    gamma[0] = 0.5f;
    for (int index = 1; index < n; ++index)
        gamma[index] = (float)(1.0 / (4.0 - gamma[index - 1]));
    gamma[n] = (float)(1.0 / (2.0 - gamma[n - 1]));

    delta[0] = (float)(((double)y[1] - y[0]) * gamma[0] * 3.0);
    for (int index = 1; index < n; ++index)
    {
        delta[index] = (float)(
            (((double)y[index + 1] - y[index - 1]) * 3.0 - delta[index - 1]) *
            gamma[index]);
    }
    delta[n] = (float)(
        (((double)y[n] - y[n - 1]) * 3.0 - delta[n - 1]) * gamma[n]);

    d[n] = delta[n];
    for (int index = n - 1; index >= 0; --index)
        d[index] = (float)(delta[index] - (double)d[index + 1] * gamma[index]);

    out->resize((size_t)n);
    GateTunnelCoeff* const coeffs = out->data();
    for (int index = 0; index < n; ++index)
    {
        coeffs[index].c0 = y[index];
        coeffs[index].c1 = d[index];
        coeffs[index].c2 = (float)(
            ((double)y[index + 1] - y[index]) * 3.0 -
            ((double)d[index] + d[index]) - d[index + 1]);
        coeffs[index].c3 = (float)(
            ((double)y[index] - y[index + 1]) * 2.0 + d[index] + d[index + 1]);
    }
}

// Retail: 0x00501720
GateTunnelCurve::GateTunnelCurve()
    : m_Minimum(0.0f)
    , m_Maximum(1.0f)
{
}

// Retail: 0x00501810
double GateTunnelCurve::Sample(float t) const
{
    // At t = 1 there is no segment left.
    int const count = (int)m_Coeffs.size();
    if (t == 1.0f)
        return m_Samples.data()[count];
    double intPart = 0.0;
    double const frac = modf((double)count * t, &intPart);
    return m_Coeffs[(int)intPart].Eval(frac);
}

// Retail: 0x005012e0
void GateTunnelCurve::Randomize(int count, float newMinimum, float newMaximum, int zeroHead,
                                 int zeroTail)
{
    std::vector<float> valueStore((size_t)count, 0.0f);
    float* const values = valueStore.data();
    m_Minimum = newMinimum;
    m_Maximum = newMaximum;
    for (int index = 0; index < count; ++index)
        values[index] = RandomInRange(m_Minimum, m_Maximum);
    for (int index = 0; index < zeroHead; ++index)
        values[index] = 0.0f;
    for (int index = count - zeroTail; index < count; ++index)
        values[index] = 0.0f;

    m_Samples.resize((size_t)count, 0.0f);
    float* const dest = m_Samples.data();
    for (int index = 0; index < count; ++index)
        dest[index] = values[index];
    GateTunnelSolveSpline(dest, count - 1, &m_Coeffs);
}

// See GateTunnel.h.
// Retail: 0x00501470
double GateTunnelCurve::Scroll(int shift)
{
    int const count = (int)m_Samples.size();
    if (shift < SCROLL_SHIFT || count < SCROLL_SHIFT)
        return 0.0;

    float* const values = m_Samples.data();
    int index = 0;
    for (; index < shift; ++index)
        values[index] = values[count - shift + index];
    for (; index < count; ++index)
        values[index] = RandomInRange(m_Minimum, m_Maximum);
    GateTunnelSolveSpline(values, count - 1, &m_Coeffs);
    // The division is one of integers.
    return (double)(-((count - shift) / (count - 1)));
}

// Retail: 0x00501750
void GateTunnelCurve::SetFromSamples(int count, float const* source, int stride)
{
    m_Samples.resize((size_t)count, 0.0f);
    float* const values = m_Samples.data();
    for (int index = 0; index < count; ++index)
        values[index] = source[index * stride];
    GateTunnelSolveSpline(values, count - 1, &m_Coeffs);
}

GateTunnelLayer::GateTunnelLayer()
{
}

// Retail: 0x004fee30
CGateTunnel::CGateTunnel()
{
    m_ID.Clear();

    TransformSetIdentity(m_Frame);
    m_LightDirection = {0.0f, 1.0f, 0.0f};

    m_ID.ID = CreateID("default");
    m_MaxRadius = 50.0f;
    m_MinRadius = 50.0f;
    m_MinRGB = {0.0f, 0.0f, 0.0f};
    m_MaxRGB = {0.0f, 0.0f, 0.0f};
    m_WriteDepthBuffer = true;
    m_NumSplineControlPoints = 11;
    m_ZRange = 0.0f;
    m_YRange = 0.0f;
    m_XRange = 0.0f;
    m_FarRadiusFactor = 1.0f;
    m_MinSpeed = 3.0e-5f;
    m_MaxSpeed = 0.06f;
    m_TimeToMaxSpeed = 8.0f;
    m_NumTSteps = 200.0f;
    m_NumSSteps = 12.0f;
    m_MinRotation = -PI_FLOAT;
    m_MaxRotation = PI_FLOAT;
    m_LayerCount = 0;
    m_State = GATE_TUNNEL_STATE_IDLE;

    EnterIdleState();
    m_Light = nullptr;
}

// Retail: 0x004ff0d0
CGateTunnel::~CGateTunnel()
{
    for (int index = 0; index < m_LayerCount; ++index)
    {
        GateTunnelLayer* const layer = &m_Layers[index];
        if (layer->Texture.Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(layer->Texture.Texture);
            layer->Texture.Texture = nullptr;
        }
    }

    if (m_Light == nullptr)
        return;

    if ((m_Light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
    m_Light->Release();
    m_Light = nullptr;
}

// Retail: 0x00501080
void CGateTunnel::EnterIdleState()
{
    m_State = GATE_TUNNEL_STATE_IDLE;
    m_Phase = 0.0f;
    m_SpeedClock = 0.0f;
    m_Ship = nullptr;
}

// New curves, and a light that is off until the first draw.
// Retail: 0x005010b0
void CGateTunnel::EnterJumpOutState()
{
    m_SpeedClock = 0.0f;
    RebuildPath(0);
    m_Radius.Randomize(m_NumSplineControlPoints, m_MinRadius, m_MaxRadius, 0, 0);
    m_Rotation.Randomize(m_NumSplineControlPoints, m_MinRotation, m_MaxRotation, PATH_ZEROED_HEAD, 0);
    RebuildColorOffsets(0);
    m_Brightness.Randomize(m_NumSplineControlPoints, BRIGHTNESS_MIN, BRIGHTNESS_MAX, 0, 0);

    void* const memory = GameLightHeapAlloc(sizeof(CGameLight));
    m_Light = memory != nullptr ? GameLightConstruct(static_cast<CGameLight*>(memory)) : nullptr;

    m_Light->SetType(LIGHT_DIRECTIONAL, false);
    Vector const origin = {0.0f, 0.0f, 0.0f};
    m_Light->SetPosition(&origin);
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    m_Light->SetColorBytes(white);
    m_Light->SetRangeRaw(LIGHT_RANGE);

    m_LightDirection = {(float)rand() * RAND_HALF_UNIT * 2.0f - 1.0f, LIGHT_DIR_Y,
                        (float)rand() * RAND_HALF_UNIT * 2.0f - 1.0f};
    m_LightDirection = Normalize(m_LightDirection);
    m_Light->SetDirection(&m_LightDirection);

    // The light is only on while the tunnel is drawn.
    if (!m_Light->Enable())
    {
        m_Light->Release();
        m_Light = nullptr;
        return;
    }
    if ((m_Light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
}

// Retail: 0x00501290
void CGateTunnel::EnterInTunnelState()
{
    m_SpeedClock = 0.0f;
}

// Retail: 0x005012a0
void CGateTunnel::EnterJumpInState()
{
    if (m_Light == nullptr)
        return;

    if ((m_Light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
    m_Light->Release();
    m_Light = nullptr;
}

// Retail: 0x004ff360
void CGateTunnel::SetState(GateTunnelState newState)
{
    m_State = newState;
    switch (newState)
    {
    case GATE_TUNNEL_STATE_IDLE:
        EnterIdleState();
        break;
    case GATE_TUNNEL_STATE_JUMP_OUT:
        EnterJumpOutState();
        break;
    case GATE_TUNNEL_STATE_IN_TUNNEL:
        EnterInTunnelState();
        break;
    case GATE_TUNNEL_STATE_JUMP_IN:
        EnterJumpInState();
        break;
    default:
        break;
    }
}

// The path goes on after a scroll. The z curve is a straight line and stays.
// Retail: 0x00500a80
void CGateTunnel::RebuildPath(int shift)
{
    if (shift > 0)
    {
        m_PathX.Scroll(shift);
        m_PathY.Scroll(shift);
        return;
    }

    int const count = m_NumSplineControlPoints;

    std::vector<float> xStore;
    xStore.resize((size_t)count, 0.0f);
    float* const xValues = xStore.data();
    m_PathX.SetRange(m_XRange * -0.5f, m_XRange * 0.5f);
    for (int index = 0; index < count; ++index)
        xValues[index] = RandomInRange(m_PathX.GetMinimum(), m_PathX.GetMaximum());
    for (int index = 0; index < PATH_ZEROED_HEAD; ++index)
        xValues[index] = 0.0f;
    m_PathX.SetFromSamples(count, xValues, 1);

    m_PathY.Randomize(m_NumSplineControlPoints, m_YRange * -0.5f, m_YRange * 0.5f,
                      PATH_ZEROED_HEAD, 0);

    // The tunnel leads away along -z.
    int const zCount = m_NumSplineControlPoints;
    std::vector<float> zStore;
    zStore.resize((size_t)zCount, 0.0f);
    float* const zValues = zStore.data();
    for (int index = 0; index < m_NumSplineControlPoints; ++index)
    {
        zValues[index] = (float)(
            -((double)index * m_ZRange / m_NumSplineControlPoints) - PATH_Z_START);
    }
    m_PathZ.SetFromSamples(m_NumSplineControlPoints, zValues, 1);
}

// Retail: 0x00500de0
void CGateTunnel::RebuildColorOffsets(int shift)
{
    if (shift > 0)
    {
        int const scrollShift = SCROLL_SHIFT;
        m_ColorOffsetR.Scroll(scrollShift);
        m_ColorOffsetG.Scroll(scrollShift);
        m_ColorOffsetB.Scroll(scrollShift);
        return;
    }
    m_ColorOffsetR.Randomize(m_NumSplineControlPoints, m_MinRGB.x, m_MaxRGB.x, 0, 0);
    m_ColorOffsetG.Randomize(m_NumSplineControlPoints, m_MinRGB.y, m_MaxRGB.y, 0, 0);
    m_ColorOffsetB.Randomize(m_NumSplineControlPoints, m_MinRGB.z, m_MaxRGB.z, 0, 0);
}

Vector CGateTunnel::PointOnPath(float t) const
{
    return TransformPoint(m_Frame, {(float)m_PathX.Sample(t), (float)m_PathY.Sample(t),
                                    (float)m_PathZ.Sample(t)});
}

Vector CGateTunnel::PathDirection(float from, float to) const
{
    // The difference is taken in the frame of the tunnel: far from the origin the distance between
    // two rings is smaller than the steps of a float.
    Vector const step = {(float)(m_PathX.Sample(to) - m_PathX.Sample(from)),
                         (float)(m_PathY.Sample(to) - m_PathY.Sample(from)),
                         (float)(m_PathZ.Sample(to) - m_PathZ.Sample(from))};
    return Normalize(RotateVector(m_Frame.rotation, step));
}

// Also turns the ship along the path.
void CGateTunnel::MoveShipAlongPath(float dt)
{
    m_SpeedClock += dt;
    float const ratio = std::min<float>(m_SpeedClock / m_TimeToMaxSpeed, 1.0f);
    m_Phase += (m_MinSpeed + (m_MaxSpeed - m_MinSpeed) * ratio) * dt;
    int const segments = m_NumSplineControlPoints - 1;
    int const segmentIndex = (int)(segments * m_Phase);

    // Near the end of the path the last part of all curves moves to the start, and the ship with
    // it.
    int const limit = m_NumSplineControlPoints - SCROLL_PAD - SCROLL_HEAD - 1;
    if (segmentIndex >= limit)
    {
        RebuildPath(SCROLL_SHIFT);
        m_Rotation.Scroll(SCROLL_SHIFT);
        m_Radius.Scroll(SCROLL_SHIFT);
        RebuildColorOffsets(SCROLL_SHIFT);
        m_Brightness.Scroll(SCROLL_SHIFT);

        m_Phase -= (float)(limit - 3) / segments;
    }

    // The ship stays level in the world.
    m_ShipPosition = PointOnPath(m_Phase);
    Vector const back = PathDirection(m_Phase + SHIP_LOOK_AHEAD, m_Phase);
    Vector const right = Normalize({back.z, 0.0f, -back.x});
    SetMatrixColumn(m_ShipOrientation, 0, right);
    SetMatrixColumn(m_ShipOrientation, 1, Cross(back, right));
    SetMatrixColumn(m_ShipOrientation, 2, back);

    // Only a ship can be moved.
    if (m_Ship != nullptr)
    {
        CObject* const obj = m_Ship->GetObject();
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
            obj->BeamObject(m_ShipPosition, m_ShipOrientation, false);
    }
}

void CGateTunnel::FlickerLight()
{
    float const dim =
        1.0f - (float)rand() * RAND_HALF_UNIT * ((float)rand() * RAND_HALF_UNIT);
    ColorRGB const colour = ColorRGB{0.8f, 0.8f, 1.0f} * (dim * 255.0f);
    unsigned char const packed[4] = {(unsigned char)colour.r, (unsigned char)colour.g,
                                     (unsigned char)colour.b, 0xff};
    m_Light->SetColorBytes(packed);

    m_LightDirection = Normalize(m_LightDirection * LIGHT_DIR_WEIGHT + RandomInCube());
    m_Light->SetDirection(&m_LightDirection);
}

// Retail: 0x004ff3c0
void CGateTunnel::Update(float dt)
{
    if (m_State == GATE_TUNNEL_STATE_IDLE)
        return;

    if (m_State == GATE_TUNNEL_STATE_IN_TUNNEL || m_State == GATE_TUNNEL_STATE_JUMP_IN)
        MoveShipAlongPath(dt);

    if (m_Light != nullptr && (m_Light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        FlickerLight();

    for (int index = 0; index < m_LayerCount; ++index)
    {
        GateTunnelLayer* const layer = &m_Layers[index];
        layer->UOffset += dt * layer->Du;
        layer->VOffset += dt * layer->Dv;
    }
}

// Retail: 0x004ffab0
void CGateTunnel::Draw(CSpaceCamera* camera)
{
    if (m_State == GATE_TUNNEL_STATE_IDLE)
        return;

    if (m_Light != nullptr && (m_Light->GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        m_Light->Enable();

    Win3DApplyCamera(AsCamera(camera));
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(m_WriteDepthBuffer);
    Win3DEnable(WIN3D_BLEND);
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    // A negative number of steps draws from far to near.
    for (int index = 0; index < m_LayerCount; ++index)
    {
        m_NumTSteps = -m_NumTSteps;
        EmitLayer(LAYER_WINDOW_AHEAD, LAYER_WINDOW_BEHIND, &m_Layers[index], index);
        m_NumTSteps = -m_NumTSteps;
    }

    Win3DEnable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(true);
    Win3DDisable(WIN3D_BLEND);
}

// Only the forward axis has the length 1.
// Retail: 0x004ffbb0
void CGateTunnel::BuildFrame(Transform* out, float t) const
{
    // At the end of the path the second point lies behind.
    float const ahead = t + FRAME_EPS > 1.0f ? t - FRAME_EPS : t + FRAME_EPS;
    Vector const forward = PathDirection(ahead, t);
    // Level in the world.
    Vector const left = {forward.z, 0.0f, -forward.x};
    SetMatrixColumn(out->rotation, 0, left);
    SetMatrixColumn(out->rotation, 1, Cross(forward, left));
    SetMatrixColumn(out->rotation, 2, forward);
    out->translation = PointOnPath(t);
}

// t0 and t1 are relative to the ship.
// Retail: 0x004ffe50
void CGateTunnel::EmitLayer(float t0, float t1, GateTunnelLayer* layer, int layerIndex)
{
    if (layerIndex == 0)
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    else if (layerIndex == 1)
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_INV_SRC_ALPHA);
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Only two render layers in the jumpgate supported");
        return;
    }

    TextureFrame textureFrame;
    DALib::g_TextureLib->GetTextureFrame(layer->Texture.Texture, 0, &textureFrame);

    float const start = std::clamp(m_Phase + t0, 0.0f, 1.0f);
    float const end = std::clamp(m_Phase + t1, 0.0f, 1.0f);
    float const span = fabsf(end - start);
    float step = 1.0f / m_NumTSteps;

    float const fromAlpha = step < 0.0f ? layer->FarAlpha : layer->NearAlpha;
    float const toAlpha = step < 0.0f ? layer->NearAlpha : layer->FarAlpha;

    struct Ring
    {
        Transform Frame;
        float Radius;
        float V;
        ColorRGB Color;
        float Alpha;
    };
    auto const ringAt = [&](float t)
    {
        Ring ring;
        BuildFrame(&ring.Frame, t);
        ring.V = t * layer->VScale + layer->VOffset;

        // The radius changes to m_FarRadiusFactor with the distance from the ship.
        float const distance = std::clamp(fabsf(t - m_Phase) / span, 0.0f, 1.0f);
        ring.Radius = (float)m_Radius.Sample(t) * layer->RadiusFactor *
                      (1.0f + (m_FarRadiusFactor - 1.0f) * distance);

        float const progress = std::min<float>(fabsf(t - start) / span + ALPHA_BIAS, 1.0f);
        float const alpha = fromAlpha + (toAlpha - fromAlpha) * progress;
        ring.Alpha = alpha * alpha * alpha;

        // The blue offset has its own curve (CB-016).
        ColorRGB const color = {layer->Color.x + (float)m_ColorOffsetR.Sample(t),
                                layer->Color.y + (float)m_ColorOffsetG.Sample(t),
                                layer->Color.z + (float)m_ColorOffsetB.Sample(t)};
        ring.Color = color * (float)m_Brightness.Sample(t);
        return ring;
    };

    int const segments = (int)m_NumSSteps;
    float t = start;
    while (step > 0.0f ? t < end : t > end)
    {
        step *= STEP_GROWTH;
        float const stepEnd = t + step;
        float const next = step > 0.0f ? std::min<float>(stepEnd, end)
                                       : std::max<float>(stepEnd, end);
        Ring const rings[2] = {ringAt(t), ringAt(next)};

        Win3DBindTexture(textureFrame.Handle);
        Win3DBegin(WIN3D_TRIANGLE_STRIP);
        for (int segment = 0; segment <= segments; ++segment)
        {
            float const turn = (float)segment / (float)segments;
            Vector const direction = {cosf(turn * TWO_PI_FLOAT), sinf(turn * TWO_PI_FLOAT), 0.0f};
            for (Ring const& ring : rings)
            {
                Vector const vertex = TransformPoint(ring.Frame, direction * ring.Radius);
                Win3DTexCoord2f(turn + layer->UOffset, ring.V);
                Win3DColor4f(ring.Color.r, ring.Color.g, ring.Color.b, ring.Alpha);
                Win3DVertex3f(vertex.x, vertex.y, vertex.z);
            }
        }
        Win3DEnd();

        t = stepEnd;
    }
}

// Retail: 0x004fedd0
CGateTunnel* GateTunnelFind(IDString const* id)
{
    unsigned const wanted = id->ID;
    for (CGateTunnel* const tunnel : g_GateTunnels)
    {
        if (tunnel->GetID().ID == wanted)
            return tunnel;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GateTunnel %s not found", __FILE__, __LINE__,
          id->GetLogString());
    return nullptr;
}

// Retail: 0x004ff3b0
void CGateTunnel::SetShip(CClientShipGameobj* ship)
{
    this->m_Ship = ship;
}

// Retail: 0x004fe180
void GateTunnelsClear()
{
    for (CGateTunnel* const tunnel : g_GateTunnels)
        delete tunnel;
    g_GateTunnels.clear();
}

// The curves are built at the end of the section.
void CGateTunnel::ReadTunnelSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname"))
            m_ID.ID = CreateID(reader.GetValueString());
        else if (reader.IsValue("write_depth_buffer"))
        {
            m_WriteDepthBuffer = reader.GetValueFloat(0) != 0.0f;
        }
        else if (reader.IsValue("num_spline_control_points"))
            m_NumSplineControlPoints = (int)reader.GetValueFloat(0);
        else if (reader.IsValue("x_range"))
            m_XRange = reader.GetValueFloat(0);
        else if (reader.IsValue("y_range"))
            m_YRange = reader.GetValueFloat(0);
        else if (reader.IsValue("z_range"))
            m_ZRange = reader.GetValueFloat(0);
        else if (reader.IsValue("min_radius"))
            m_MinRadius = reader.GetValueFloat(0);
        else if (reader.IsValue("max_radius"))
            m_MaxRadius = reader.GetValueFloat(0);
        else if (reader.IsValue("far_radius_factor"))
            m_FarRadiusFactor = reader.GetValueFloat(0);
        else if (reader.IsValue("min_speed"))
            m_MinSpeed = reader.GetValueFloat(0);
        else if (reader.IsValue("max_speed"))
            m_MaxSpeed = reader.GetValueFloat(0);
        else if (reader.IsValue("time_to_max_speed"))
            m_TimeToMaxSpeed = reader.GetValueFloat(0);
        else if (reader.IsValue("num_t_steps"))
            m_NumTSteps = reader.GetValueFloat(0);
        else if (reader.IsValue("num_s_steps"))
            m_NumSSteps = reader.GetValueFloat(0);
        else if (reader.IsValue("min_rotation"))
            m_MinRotation = reader.GetValueFloat(0);
        else if (reader.IsValue("max_rotation"))
            m_MaxRotation = reader.GetValueFloat(0);
        else if (reader.IsValue("min_rgb"))
            m_MinRGB = ReadByteColor(reader);
        else if (reader.IsValue("max_rgb"))
            m_MaxRGB = ReadByteColor(reader);
    }

    if (m_NumSplineControlPoints > 0)
    {
        RebuildPath(0);
        m_Radius.Randomize(m_NumSplineControlPoints, m_MinRadius, m_MaxRadius, 0, 0);
        m_Rotation.Randomize(m_NumSplineControlPoints, m_MinRotation, m_MaxRotation, PATH_ZEROED_HEAD, 0);
        RebuildColorOffsets(0);
        m_Brightness.Randomize(m_NumSplineControlPoints, BRIGHTNESS_MIN, BRIGHTNESS_MAX, 0, 0);
    }
}

void CGateTunnel::ReadLayerSection(INIReader& reader)
{
    if (m_LayerCount >= 2)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: more than two layers specified in gate tunnel %s",
              __FILE__, __LINE__, m_ID.GetLogString());
        return;
    }

    GateTunnelLayer* const layer = &m_Layers[m_LayerCount];
    ++m_LayerCount;
    layer->Color = {0.5f, 0.5f, 0.5f};
    layer->NearAlpha = 1.0f;
    layer->RadiusFactor = 1.0f;
    layer->FarAlpha = 0.0f;
    layer->UOffset = 0.0f;
    layer->VOffset = 0.0f;
    layer->Du = 0.09f;
    layer->Dv = 0.07f;
    layer->VScale = 10.0f;

    while (reader.ReadValue())
    {
        if (reader.IsValue("color"))
            layer->Color = ReadByteColor(reader);
        if (reader.IsValue("near_alpha"))
            layer->NearAlpha = reader.GetValueFloat(0);
        else if (reader.IsValue("far_alpha"))
            layer->FarAlpha = reader.GetValueFloat(0);
        else if (reader.IsValue("radius_factor"))
            layer->RadiusFactor = reader.GetValueFloat(0);
        else if (reader.IsValue("u_offset"))
            layer->UOffset = reader.GetValueFloat(0);
        else if (reader.IsValue("v_offset"))
            layer->VOffset = reader.GetValueFloat(0);
        else if (reader.IsValue("du"))
            layer->Du = reader.GetValueFloat(0);
        else if (reader.IsValue("dv"))
            layer->Dv = reader.GetValueFloat(0);
        else if (reader.IsValue("v_scale"))
            layer->VScale = reader.GetValueFloat(0);
        else if (reader.IsValue("texture"))
        {
            TexShape* const shape = g_EffectShapeDB.Find(reader.GetValueString());
            if (shape != nullptr)
                layer->Texture.SetTexture(shape->Texture);
            else
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Couldn't find Effect shape %s for the Gate Tunnel",
                      __FILE__, __LINE__, reader.GetValueString());
            }
        }
    }
}

// Retail: 0x004fe1c0
void CGateTunnel::LoadINI(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;

    CGateTunnel* tunnel = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("gate_tunnel"))
        {
            tunnel = new (std::nothrow) CGateTunnel();
            tunnel->ReadTunnelSection(reader);
            g_GateTunnels.push_back(tunnel);
        }
        else if (reader.IsHeader("layer"))
        {
            if (tunnel == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s has a [layer] before the first [gate_tunnel]; ignored\n",
                      __FILE__, __LINE__, path);
                continue;
            }
            tunnel->ReadLayerSection(reader);
        }
    }
}
