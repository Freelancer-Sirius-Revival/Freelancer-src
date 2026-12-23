// CEngineLight, a light of the client: a D3DLIGHT8 with a position, an orientation and optional
// curves for its brightness and colour.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"
#include "Common/ColorRGB.h"
#include "Render/D3DLight8.h"

// The light holds a reference on each of its curves.
#include "GraphLibrary.h"
#include "Common/MetaList.h"

struct ICamera;
struct ThornLightProps;
class Csys;

// "type" of [LightSource]. The values 1 to 3 are those of D3DLIGHTTYPE.
enum EngineLightType : int
{
    LIGHT_AMBIENT = -2,      // "AMBIENT"
    LIGHT_NONE = -1,         // an unknown type
    LIGHT_POINT = 1,         // "POINT"
    LIGHT_SPOT = 2,          // "CONE"
    LIGHT_DIRECTIONAL = 3,   // "DIRECTIONAL"
};

// CEngineLight::m_Flags
enum EngineLightFlags
{
    // The search for nearby lights skips these unless it asks for them.
    LIGHT_FLAG_DYNAMIC = 0x01,
    LIGHT_FLAG_HAS_CURVE = 0x02,   // has at least one curve
    LIGHT_FLAG_REGISTERED = 0x04, // known to the pipeline
    LIGHT_FLAG_ENABLED = 0x08,    // is on
    LIGHT_FLAG_LINKED = 0x10,     // in the list of the lights that are applied now
    LIGHT_FLAG_HAS_D3D = 0x20      // set by SetLight
};

struct CEngineLight
{
    // Unknown types become LIGHT_NONE.
    explicit CEngineLight(int lightType = LIGHT_NONE);
    virtual ~CEngineLight();
    virtual bool Enable();
    virtual void Disable();

    D3DLight8 const& GetD3d() const { return m_D3d; }
    Vector const& GetPosition() const { return m_Position; }
    int GetType() const { return m_Type; }
    unsigned char GetFlags() const { return m_Flags; }

    // Switch off all lights that are applied now.
    static void ClearRegisteredList();

private:
    // The list of the lights that are applied now.
    CEngineLight* m_RegListNext;
    CEngineLight* m_RegListPrev;
    D3DLight8 m_D3d;
    Matrix m_Orient;
    Vector m_Position;
    ColorRGB m_Color;       // 0..1, equal to m_D3d.Diffuse
    int m_Type;             // EngineLightType
    // EngineLightFlags
    unsigned char m_Flags;
    // "ambient_curve": the brightness of an ambient light over the distance.
    IGraph* m_AmbientCurve;
    IGraph* m_ZoneCurve;    // "atten_curve": the brightness over the distance
    IGraph* m_ColorCurve;   // "color_curve": the colour over time
    // The length of m_ColorCurve in seconds.
    float m_ColorCurvePeriod;

public:
    // Position and Direction are not copied.
    void SetLight(D3DLight8 const* source);

    // The D3DLIGHT8 gets the position with a negated Z.
    void SetPosition(Vector const* pos3);

    void SetOrientation(Matrix const* orient);

    void SetTransform(Matrix const* orient, Vector const* pos3);

    // Give a changed D3DLIGHT8 to the pipeline.
    void PushUpdate();

    void SetType(int lightType, bool dynamic);

    // Changes only the range, neither the attenuation nor the pipeline's light.
    void SetRangeRaw(float range);

    // Also sets an attenuation that leaves 1/17 of the brightness at the radius.
    void SetRadius(float radius);

    // Changes only the third column of the orientation.
    void SetDirection(Vector const* dir3);

    void SetColorBytes(unsigned char const rgb[3]);

    // The full angle in degrees; the inner cone has half of it. The pipeline's light is not
    // updated.
    void SetConeAngle(float degreesFullAngle);

    // For an ambient light the same as "ambient_curve". A message box appears when the graph does
    // not exist.
    void SetAttenCurve(char const* graphName);

    // period is in seconds.
    void SetColorCurve(char const* graphName, float period);

    // Read one key of [LightSource]: pos, range, color, type, attenuation, direction,
    // ambient_curve, atten_curve or color_curve. False for any other key.
    bool ReadValue(char const* name, char const* value);

    // Whether the light is on and reaches a sphere of extraRadius at the point. A directional light
    // without a curve reaches everything.
    bool AffectsPoint(float const* point3, float extraRadius) const;

    // The colour at a distance and at the present time, 0..1. Returns whether a curve changed it.
    bool GetEffectiveColor(float dist, float* outColor3);

    // The direction toward point for a light with a position, otherwise the light's own direction
    // reversed. outDist gets the distance to point and can be null.
    Vector* ComputeDirection(Vector* outDir3, float const* point, float* outDist);

    // The light at a point: direction and colour. An ambient light is added to outAmbient3. False
    // without writing anything when the light is off.
    bool Sample(float const* point, float* outDir3, float* outAmbient3, float* outColor3);

    // Apply the light to an object at pos3; an ambient light is added to outAmbient. camera is
    // needed when the pipeline takes lights in view space. Returns whether the light has an effect.
    bool ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* outAmbient);

private:
    bool ReplaceCurve(IGraph*& curve, char const* graphName);
    void StoreD3dDirection(Vector const& direction);
    void StoreOrientationZ(Vector const& direction);
    void PushLightUpdate();
    void StoreType(int lightType, bool alsoD3DType);
    // Set the D3DLIGHT8 in view space.
    void SoftCameraRewriteLight(ICamera* camera, Vector const* dirWorld);
    void LinkIntoRegisteredList();
    void UnlinkFromList();
    void DestructLightBody();
};

// rgb3 is 0..255. The result has the alpha 255.
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3);
// To 0..1.
float* EngineLightUnpackColorBytes(unsigned char const* rgbBytes, float* outRGB3);
// LIGHT_NONE with an error for an unknown name.
EngineLightType EngineLightParseType(char const* text);

// Cut to 127 characters.
struct LightCurveName
{
    char Text[0x80];

    LightCurveName* Init(char const* source);
};

// Create a light for a Thorn script, switched on. direction is relative to frame12. Release it with
// EngineLightDestroy.
CEngineLight* EngineLightCreate(Csys const* frame12, D3DLight8 const* source,
                                Vector const* direction);

D3DLight8 const* ThornLightPropsD3d(ThornLightProps const* props);
Vector const* ThornLightPropsTarget(ThornLightProps const* props);
void EngineLightDestroy(CEngineLight* light);

// The present ambient colour as R, G, B; a null pointer is skipped.
void EngineLightGetAmbientRGBBytes(unsigned char* outRGB);

// Replace the applied lights by these. Ambient lights are added to the present ambient colour. With
// the lighting option off, all lights are off.
void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3);

// Set the ambient colour (R, G, B), scaled by [Lighting] ambient_tint.
void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3]);
