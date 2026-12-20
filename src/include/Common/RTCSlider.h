// RtcSlider, the table of slider-controlled settings of the real-time cutscene scripts, and the
// RTCSliderSetting record.
//
// Implemented in Core/RTCSlider.cpp. See docs/re/common.md (RtcSlider).
//
// Retail: Common.dll, namespace RtcSlider.

#pragma once

#include "Exports.h"

// ---------------------------------------------------------------------------
// RtcSlider — the slider value and a map of named settings.
// set → CompareMode SLIDER_COMPARE_AT_LEAST (enabled if Threshold <= slider).
// set_less → CompareMode SLIDER_COMPARE_BELOW (enabled if slider < Threshold).
// ---------------------------------------------------------------------------
struct RTCSliderSetting
{
    unsigned NameID;
    float Threshold;
    int CompareMode;
};

// RTCSliderSetting::CompareMode: "set" enables the setting while the slider is at or above the
// threshold, "set_less" while it is below.
enum SliderCompareMode
{
    SLIDER_COMPARE_AT_LEAST = 0,
    SLIDER_COMPARE_BELOW = 1
};

namespace RtcSlider
{
    COMMON_API void __cdecl Load(char const* path);  // retail: load
    // Unknown settings are enabled. A zero CRC skips the lookup and is also enabled.
    COMMON_API bool __cdecl IsEnabled(char const* name);  // retail: is_enabled
    COMMON_API bool __cdecl IsEnabled(unsigned long nameCRC);  // retail: is_enabled
    COMMON_API void __cdecl SetSlider(float value);  // retail: set_slider
    COMMON_API float __cdecl GetSlider();  // retail: get_slider
    COMMON_API float __cdecl GetFpsCap();  // retail: get_fps_cap
    COMMON_API float __cdecl GetDefaultFpsCap();  // retail: get_default_fps_cap
    // Returns true; both arguments are ignored. RoomData's loaders call it on every priority
    // token before CreateID.
    // retail: validate_setting
    COMMON_API bool __cdecl ValidateSetting(char const* name, char const* fileName);
}
