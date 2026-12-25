// Immediate-mode drawing in the style of OpenGL on top of IRenderPipeline. The client draws its
// flat geometry with it.
//
// Retail: freelancer.exe, Client\cmn\OpenGL.cpp.

#pragma once

#include "Math/Math3D.h"
#include "Common/ColorRGB.h"
#include "Common/ColorRGBA8.h"

// Vertices are collected in a static buffer of 0x3000 vertices and drawn by Win3DEnd. A vertex has
// a position, a packed colour and one texture coordinate.

struct CSpaceCamera;
struct RpTextureHandle;

// The numbers are not those of OpenGL.
enum Win3DPrimitive
{
    WIN3D_POINTS        = 1,
    WIN3D_LINES         = 2,
    WIN3D_LINE_STRIP     = 3,
    WIN3D_TRIANGLES     = 4,
    WIN3D_TRIANGLE_STRIP = 5,
    WIN3D_TRIANGLE_FAN   = 6,
    WIN3D_LINE_LOOP      = 7,
    WIN3D_QUADS         = 8,
    WIN3D_POLYGON       = 9
};

void Win3DBegin(int primitiveMode);

// A vertex that no longer fits is dropped, with a warning at most once a second.
void Win3DVertex3f(float x, float y, float z);

// Components are clamped to 0..1.
void Win3DColor4f(float r, float g, float b, float a);

void Win3DColor3f(float r, float g, float b);

void Win3DColor3Ub(unsigned char r, unsigned char g, unsigned char b);

void Win3DColor3Ubv(const unsigned char* rgb);

void Win3DColor4Ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a);

void Win3DColor4Ubv(ColorRGBA8 const& colour);

void Win3DTexCoord2f(float u, float v);

// Sets the colour that ClearWin3DBuffers uses.
void Win3DSetPipelineClearColor(float r, float g, float b, float a);

// The bits of glClear. Other bits are ignored.
enum Win3DClearBits
{
    WIN3D_CLEAR_COLOUR = 0x4000,
    WIN3D_CLEAR_DEPTH  = 0x0100
};

void ClearWin3DBuffers(unsigned int bits);

// Clears the colour buffer to R, G, B, A bytes and also the depth buffer.
void ClearWin3DBuffersToColor(unsigned char const* rgba);

void Win3DEnd();

enum Win3DCapability
{
    WIN3D_CULL_FACE  = 0xb44,
    WIN3D_LIGHTING_CAP = 0xb50,
    WIN3D_FOG       = 0xb60,   // only for Win3DDisable
    WIN3D_DEPTH_TEST = 0xb71,
    WIN3D_BLEND     = 0xbe2,
    WIN3D_TEXTURE2D = 0xde1
};

// The values of D3DBLEND.
enum Win3DBlendFactor
{
    WIN3D_BLEND_ONE         = 2,
    WIN3D_BLEND_SRC_ALPHA    = 5,
    WIN3D_BLEND_INV_SRC_ALPHA = 6
};

// WIN3D_DEPTH_TEST also writes the depth function and the depth write flag again.
void Win3DEnable(int capability);
void Win3DDisable(int capability);

// Also enables WIN3D_TEXTURE2D until the next Win3DEnd.
void Win3DBindTexture(RpTextureHandle* textureHandle);

// Returns its argument.
void* Win3DClampTextureCoordinates(void* passThrough);
void Win3DWrapTextureCoordinates();

// A D3DCMPFUNC value.
void Win3DSetDepthFunc(int compareFunc);
// Win3DBlendFactor values.
void Win3DSetBlendFunc(int sourceFactor, int destFactor);

void Win3DSetDepthWrite(bool enabled);

// Without a camera the viewport is the whole surface. The file and line are not used.
struct ICamera;
void Win3DSetViewport(ICamera const* cam, const char* sourceFile, int sourceLine);

enum Win3DQuery
{
    WIN3D_QUERY_VIEWPORT = 0xba2
};

// Returns x, y, width and height, with y counted upwards from the bottom of the surface.
void Win3DGetViewport(int query, int* out4);

// Takes the values that Win3DGetViewport returns.
void Win3DSetViewportRect(int x, int y, int width, int height, const char* sourceFile,
                          int sourceLine);

// Like Win3DSetOrtho2D with the size of the camera's viewport.
void Win3DSetOrtho2DForCamera(CSpaceCamera* cam);

// The arguments are in the order of glOrtho. Also resets the modelview to the identity.
void Win3DSetProjection(float left, float right, float bottom, float top, float nearPlane,
                        float farPlane);

// One unit is a pixel, y points down.
void Win3DSetOrtho2D();

// fovDeg in degrees. Does not change the modelview.
void Win3DSetPerspective(float fovDeg, float aspect, float nearPlane, float farPlane);

void Win3DApplyCameraPerspective(ICamera const* camera);

// Sets the camera's projection and its view.
void Win3DApplyCamera(ICamera* camera);

// There is one saved projection; a second push replaces it.
void Win3DPushProjection();
void Win3DPopProjection();

// Sets the cached states to their defaults. Does not change the pipeline.
void Win3DResetState();

// Turns the projection cache on, unless GAME_OPT_LIKE_PETAL is set.
void Win3DOnPresentFrame();

// Used by Win3DEnd.
extern Transform g_Win3DModelview;

void Win3DIdentityRotation3X3(Matrix* out);

// camera may be null; then xform is the modelview, with the shear of a shifted widescreen HUD
// window.
void Win3DBindModelview(ICamera* camera, Transform const* xform);

// Writes cols * rows points of three floats: rings from pole to pole.
void Win3DBuildSpherePoints(float* outPoints, float radius, int cols, int rows);

// Draws the points of Win3DBuildSpherePoints as rings and meridians, untextured.
void Win3DDrawSphereGrid(const float* points, int cols, int rows);

// cols * rows must not exceed 0x400.
void Win3DDrawWireSphere(ICamera* camera, Transform const* xform, float radius, int cols, int rows);

// out may be one of the inputs.
void Win3DVec3Add(Vector* out, Vector const* a, Vector const* b);
void Win3DVec3Sub(Vector* out, Vector const* a, Vector const* b);

struct Win3DFuzzyLine
{
    bool Curved;            // false: a straight line, true: an arc
    // A texture record of ITextureLibrary2; null draws an untextured line strip.
    void* Texture;
    Vector Start;
    // The arc ends in this direction from Control, at the distance of Start.
    Vector End;
    Vector Control;        // centre of the arc
    Vector EyePos;         // the textured quads turn towards it
    ColorRGB Color;
    float Width;             // length of a segment
    float JitterScale;       // largest offset of a point as a multiple of Width
    float SideScale;         // width of the quads, straight line only
};

// Draws a line with random offsets in segments of about Width: a line strip, or with a texture one
// additive quad per segment that faces the eye. A curved line goes to Win3DDrawFuzzyArc.
void Win3DDrawFuzzyLine(Win3DFuzzyLine const* line);

// Draws the arc about Control from Start to End in the same way.
void Win3DDrawFuzzyArc(Win3DFuzzyLine const* line);
