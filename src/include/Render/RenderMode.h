// The display mode for SelectMode and CreateBuffers.
//
// Exists only in this project.

#pragma once

struct PipelineDisplayMode
{
    unsigned int Index;
    int Width;
    int Height;
    int RefreshRate;
    int Format;
};

struct RenderMode
{
    int ModeIndex;    // a negative index lets CreateBuffers search
    int RefreshRate;  // not used
    int Width;
    int Height;
    int ColorBpp;     // -1 for that of the display
    int DepthBpp;     // -1 for as many as ColorBpp
    int StencilBpp;
    int Interval;     // 0 presents at once
    int BufferCount;  // with the front buffer
    // True: full screen flips the buffers, a window waits for the vertical blank when Interval is
    // not 0.
    bool SwapFlip;
    unsigned char Fullscreen;
};
