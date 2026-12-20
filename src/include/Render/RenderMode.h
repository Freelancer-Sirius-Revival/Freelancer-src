// RenderMode, the display mode the render pipeline's SelectMode / CreateBuffers take and
// CreateBuffers / GetModeBlob hand back (RP8's mode record).
//
// Exists only in this project.

#pragma once

// A mode listed by GetDisplayModeEnum. The original has a second format after these fields;
// nothing reads it.
struct PipelineDisplayMode
{
    unsigned int Index;
    int Width;
    int Height;
    int RefreshRate;
    int Format;  // TextureFormatIndex
};

struct RenderMode
{
    int ModeIndex;    // an adapter mode index; < 0 lets CreateBuffers select one
    int RefreshRate;  // the client passes 60; the pipeline does not read it
    int Width;
    int Height;
    int ColorBpp;     // colour bits per pixel, -1 = the display's
    int DepthBpp;     // depth bits, -1 = any
    int StencilBpp;   // stencil bits
    int Interval;     // present interval, 0 = immediate
    int BufferCount;  // front and back buffers
    // Nonzero: full screen flips through BufferCount - 1 back buffers, windowed presents
    // with a vsync copy when Interval is set; CreateBuffers writes back 1 for a flip or copy
    // swap effect.
    unsigned char SwapFlip;
    unsigned char Fullscreen;
};
