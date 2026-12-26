// Text alignment, the rectangles Rect and ViewRect, the mission log data and the layout of rich
// text.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Common/Exports.h"

#include <cstddef>

class CTextRenderContext;
class CDeviceTRC;

// The JUST tag of RDLX.
enum TextJustify
{
    TEXT_JUSTIFY_LEFT = 0,
    TEXT_JUSTIFY_CENTER = 1,
    TEXT_JUSTIFY_RIGHT = 2,
    TEXT_JUSTIFY_PATH = 3   // the name is a guess; no tag sets it
};

struct tagRECT;
class RenderDisplayList;

struct COMMON_API Rect
{
    int Left;
    int Top;
    int RectWidth;
    int RectHeight;

    Rect();
    Rect(int left, int top, int width, int height);

    void Clear();  // retail: clear
    void Init(int left, int top, int width, int height);          // retail: init
    void InitFromLtrb(int left, int top, int right, int bottom);          // retail: init_from_ltrb

    int Rightmost() const;  // retail: rightmost
    int Bottommost() const;  // retail: bottommost
    int Area() const;  // retail: area
    bool Null() const;  // retail: null
    bool Nonnull() const;  // retail: nonnull

    int Leftmost() const;  // retail: leftmost
    int Topmost() const;  // retail: topmost
    int Width() const;  // retail: width
    int Height() const;  // retail: height

    void GetCenter(int* outX, int* outY) const;  // retail: get_center
    bool PointIsInside(int x, int y) const;  // retail: point_is_inside
};

// Equal fields, or both rectangles empty (a side of 0).
COMMON_API bool operator==(const Rect& a, const Rect& b);

// Not the opposite of ==: here a rectangle is empty unless both sides are positive.
COMMON_API bool operator!=(const Rect& a, const Rect& b);

// A rectangle by its edges.
struct ViewRect
{
    int Left;
    int Top;
    int Right;      // inclusive
    int Bottom;     // inclusive
};

COMMON_API ViewRect __cdecl RectToViewRect(const Rect& in);  // retail: Rect_to_ViewRect
COMMON_API Rect __cdecl ViewRectToRect(const ViewRect& in);  // retail: ViewRect_to_Rect
COMMON_API tagRECT __cdecl RectToRECT(const Rect& in);  // retail: Rect_to_RECT
COMMON_API Rect __cdecl RECTToRect(const tagRECT& in);  // retail: RECT_to_Rect
COMMON_API Rect __cdecl RectIntersect(const Rect& a, const Rect& b);  // retail: rect_intersect
COMMON_API Rect __cdecl RectUnion(const Rect& a, const Rect& b);  // retail: rect_union

// The mission log data of a packet or a save: this header, then Count packed FmtStrs.
struct MissionLogDataHeader
{
    int Type;   // +0x00, MISSION_LOG_DATA_*
    int Count;  // +0x04
};
static_assert(offsetof(MissionLogDataHeader, Count) == 0x04, "FMissionLogDataHeader::Count offset");
static_assert(sizeof(MissionLogDataHeader) == 0x08, "FMissionLogDataHeader size");

constexpr int MISSION_LOG_DATA_EMPTY = 0;
constexpr int MISSION_LOG_DATA_ONE_FMTSTR = 1;

struct FmtStr;
COMMON_API void __cdecl AppendMissionLogData(const FmtStr* fmt, unsigned char*& buffer, int& offset, int maxSize);
COMMON_API void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining);
COMMON_API int __cdecl PackMissionLogData(int type, const FmtStr* fmt, unsigned char* buffer, int maxSize);

class CTextRenderContext;
class RenderDisplayList;
// Lays out rdl in lines of at most maxWidth and writes clones of the nodes with their positions to
// outRdl. singleLine cuts the text after one line and marks the cut with a dot. True when text was
// split, moved to the next line or left out.
COMMON_API bool __cdecl LayoutRichText(CTextRenderContext& ctx, const RenderDisplayList& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap);
// Compares the text and skips all other nodes. The result is below 0, 0 or above 0 as for strcmp.
// retail: lex_compare
COMMON_API int __cdecl LexCompare(const RenderDisplayList& a, const RenderDisplayList& b, bool caseSensitive);
