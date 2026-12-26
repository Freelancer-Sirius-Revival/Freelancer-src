// Rect, and the conversions between Rect, ViewRect and the Windows RECT.
//
// Retail: Common.dll.

#include "Common/RichText.h"

#include <windows.h> // RECT

Rect::Rect()
{
    Left = 0;
    Top = 0;
    RectWidth = 0;
    RectHeight = 0;
}

Rect::Rect(int left, int top, int width, int height)
{
    Left = left;
    Top = top;
    RectWidth = width;
    RectHeight = height;
}

void Rect::Clear()
{
    Left = 0;
    Top = 0;
    RectWidth = 0;
    RectHeight = 0;
}

void Rect::Init(int left, int top, int width, int height)
{
    Left = left;
    Top = top;
    RectWidth = width;
    RectHeight = height;
}

void Rect::InitFromLtrb(int left, int top, int right, int bottom)
{
    Left = left;
    Top = top;
    RectWidth = (right - left) + 1;
    RectHeight = (bottom - top) + 1;
}

int Rect::Rightmost() const
{
    return Left + RectWidth - 1;
}

int Rect::Bottommost() const
{
    return Top + RectHeight - 1;
}

int Rect::Area() const
{
    return RectWidth * RectHeight;
}

bool Rect::Null() const
{
    return RectWidth == 0 || RectHeight == 0;
}

// Not the opposite of Null: a negative side fails both.
bool Rect::Nonnull() const
{
    return RectWidth > 0 && RectHeight > 0;
}

int Rect::Leftmost() const
{
    return Left;
}

int Rect::Topmost() const
{
    return Top;
}

int Rect::Width() const
{
    return RectWidth;
}

int Rect::Height() const
{
    return RectHeight;
}

// With an even size the left or upper one of the two middle pixels.
// Retail: 0x0631e2a0
void Rect::GetCenter(int* outX, int* outY) const
{
    if (outX)
    {
        *outX = (2 * Left + RectWidth - 1) / 2;
    }
    if (outY)
    {
        *outY = (2 * Top + RectHeight - 1) / 2;
    }
}

// Retail: 0x0631e2e0
bool Rect::PointIsInside(int x, int y) const
{
    return x >= Left && x < Left + RectWidth && y >= Top && y < Top + RectHeight;
}

// Retail: 0x0631e320
bool operator==(const Rect& a, const Rect& b)
{
    const bool fieldsEqual = (a.Left == b.Left) && (a.Top == b.Top) &&
                              (a.RectWidth == b.RectWidth) && (a.RectHeight == b.RectHeight);
    const bool bothNull = a.Null() && b.Null();
    return fieldsEqual || bothNull;
}

// Retail: 0x0631e390
bool operator!=(const Rect& a, const Rect& b)
{
    const bool fieldsDiffer = (a.Left != b.Left) || (a.Top != b.Top) ||
                               (a.RectWidth != b.RectWidth) || (a.RectHeight != b.RectHeight);
    const bool aNonEmpty = (a.RectWidth > 0) && (a.RectHeight > 0);
    const bool bNonEmpty = (b.RectWidth > 0) && (b.RectHeight > 0);
    return fieldsDiffer && (aNonEmpty || bNonEmpty);
}

// Retail: 0x0631e5f0
ViewRect __cdecl RectToViewRect(const Rect& in)
{
    ViewRect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.Right = in.RectWidth + in.Left - 1;
    out.Bottom = in.RectHeight + in.Top - 1;
    return out;
}

// Retail: 0x0631e620
Rect __cdecl ViewRectToRect(const ViewRect& in)
{
    Rect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.RectWidth = in.Right - in.Left + 1;
    out.RectHeight = in.Bottom - in.Top + 1;
    return out;
}

// The right and bottom edge are one less than those of RectToViewRect.
// Retail: 0x0631e580
tagRECT __cdecl RectToRECT(const Rect& in)
{
    tagRECT out;
    out.left = in.Left;
    out.top = in.Top;
    out.right = in.Left + in.RectWidth - 2;
    out.bottom = in.Top + in.RectHeight - 2;
    return out;
}

// Retail: 0x0631e5b0
Rect __cdecl RECTToRect(const tagRECT& in)
{
    Rect out;
    out.Left = in.left;
    out.Top = in.top;
    out.RectWidth = in.right - in.left + 2;
    out.RectHeight = in.bottom - in.top + 2;
    return out;
}

COMMON_API Rect __cdecl RectIntersect(const Rect& a, const Rect& b)
{
    int aLeft = a.Left;
    int bLeft = b.Left;
    int aRight = aLeft - 1 + a.RectWidth;
    int bRight = bLeft - 1 + b.RectWidth;

    int outLeft = (aLeft >= bLeft) ? aLeft : bLeft;
    int outRight = (aRight <= bRight) ? aRight : bRight;

    if (outLeft <= outRight)
    {
        int aTop = a.Top;
        int bTop = b.Top;
        int aBottom = aTop - 1 + a.RectHeight;
        int bBottom = bTop - 1 + b.RectHeight;

        int outTop = (aTop >= bTop) ? aTop : bTop;
        int outBottom = (aBottom <= bBottom) ? aBottom : bBottom;

        if (outTop <= outBottom)
        {
            Rect out;
            out.Left = outLeft;
            out.Top = outTop;
            out.RectWidth = outRight - outLeft + 1;
            out.RectHeight = outBottom - outTop + 1;
            return out;
        }
    }

    Rect out;
    out.Left = 0;
    out.Top = 0;
    out.RectWidth = 0;
    out.RectHeight = 0;
    return out;
}

// An empty rectangle is ignored. When both are empty the result is b.
COMMON_API Rect __cdecl RectUnion(const Rect& a, const Rect& b)
{
    if (a.RectWidth == 0 || a.RectHeight == 0)
    {
        return b;
    }

    if (b.RectWidth != 0 && b.RectHeight != 0)
    {
        int aLeft = a.Left;
        int aRight = aLeft - 1 + a.RectWidth;
        int aTop = a.Top;
        int aBottom = aTop - 1 + a.RectHeight;

        int bLeft = b.Left;
        int bRight = bLeft - 1 + b.RectWidth;
        int bTop = b.Top;
        int bBottom = bTop - 1 + b.RectHeight;

        int outLeft = (aLeft < bLeft) ? aLeft : bLeft;
        int outRight = (aRight > bRight) ? aRight : bRight;
        int outTop = (aTop < bTop) ? aTop : bTop;
        int outBottom = (aBottom > bBottom) ? aBottom : bBottom;

        Rect out;
        out.Left = outLeft;
        out.Top = outTop;
        out.RectWidth = outRight - outLeft + 1;
        out.RectHeight = outBottom - outTop + 1;
        return out;
    }

    return a;
}
