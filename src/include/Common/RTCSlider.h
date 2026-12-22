// The detail slider of the cutscenes. A setting is on or off depending on the slider. See
// docs/re/common.md (RtcSlider).
//
// Retail: Common.dll, namespace RtcSlider.

#pragma once

#include "Exports.h"

struct RTCSliderSetting
{
    unsigned NameID;
    float Threshold;
    int CompareMode;
};

// "set" switches a setting on from the threshold upwards, "set_less" below it.
enum SliderCompareMode
{
    SLIDER_COMPARE_AT_LEAST = 0,
    SLIDER_COMPARE_BELOW = 1
};

namespace RtcSlider
{
    COMMON_API void __cdecl Load(char const* path);  // retail: load
    // Also true for an unknown setting and for 0.
    COMMON_API bool __cdecl IsEnabled(char const* name);  // retail: is_enabled
    COMMON_API bool __cdecl IsEnabled(unsigned long nameCRC);  // retail: is_enabled
    COMMON_API void __cdecl SetSlider(float value);  // retail: set_slider
    COMMON_API float __cdecl GetSlider();  // retail: get_slider
    COMMON_API float __cdecl GetFpsCap();  // retail: get_fps_cap
    COMMON_API float __cdecl GetDefaultFpsCap();  // retail: get_default_fps_cap
}
