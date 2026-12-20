// RtcSlider, the performance slider: loads named settings from an ini file and says which are
// enabled at the current slider value, and gives the frame-rate cap.
//
// GetFpsCap checks fps_20_cap before fps_30_cap and falls back to [Graphics] max_fps.
// The declarations are in RTCSlider.h.
//
// Retail: Common.dll, Common\RtcSlider.cpp.

#include "Common/NewCharDB.h"
#include "Common/FLIDMaker.h"
#include "Common/RTCSlider.h"

#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "DACOM/FdumpSeverity.h"

#include <map>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Constants local to this file.
namespace
{
    // RTCSliderSetting::CompareMode: "set" enables the setting while the slider is at or above
    // the threshold, "set_less" while it is below.
    enum SliderCompareMode
    {
        SLIDER_COMPARE_AT_LEAST = 0,
        SLIDER_COMPARE_BELOW = 1
    };
} // namespace

// Helpers local to this file.
namespace
{
    // The frame-rate cap with neither fps_20_cap nor fps_30_cap enabled.
    float s_DefaultFpsCap = 200.0f;
    const float FPS_CAP30 = 30.0f;
    const float FPS_CAP20 = 20.0f;

    const DecompExtended::Key FPS_KEYS[] = {
        DecompExtended::Float("Graphics", "max_fps", &s_DefaultFpsCap, 200.0f,
                            DecompExtended::SIDE_CLIENT, "frames per second",
                            "Frame-rate limit of the client while neither of the performance "
                            "settings fps_20_cap and fps_30_cap (rtcslider.ini) is in force. The "
                            "client waits between frames until 1/max_fps seconds have passed.")
            .AtLeast(1.0),
    };

    DecompExtended::Registration s_FpsKeysRegistration(FPS_KEYS);

    float s_RTCSliderValue = 0.0f;
    std::map<unsigned, RTCSliderSetting> s_RTCSliderSettings;

    // The setting test; NaN and any other mode are false.
    bool SettingIsEnabled(RTCSliderSetting const& setting)
    {
        if (setting.CompareMode == SLIDER_COMPARE_AT_LEAST)
            return setting.Threshold <= s_RTCSliderValue;
        if (setting.CompareMode == SLIDER_COMPARE_BELOW)
            return s_RTCSliderValue < setting.Threshold;
        return false;
    }

    // Looks nameID up in the settings map.
    // Retail: 0x06301640
    RTCSliderSetting const* FindSliderSetting(unsigned nameID)
    {
        std::map<unsigned, RTCSliderSetting>::const_iterator it = s_RTCSliderSettings.find(nameID);
        if (it == s_RTCSliderSettings.end())
            return nullptr;
        return &it->second;
    }

    // An id already present keeps its first record.
    // Retail: 0x0627a8a0
    void InsertSliderSetting(unsigned nameID, float threshold, int compareMode)
    {
        if (s_RTCSliderSettings.find(nameID) != s_RTCSliderSettings.end())
            return;

        RTCSliderSetting setting;
        setting.NameID = nameID;
        setting.Threshold = threshold;
        setting.CompareMode = compareMode;
        s_RTCSliderSettings[nameID] = setting;
    }
} // namespace

// Adds thresholds from [RtcSlider]. A setting loaded earlier keeps its first threshold.
// Retail: 0x0627a5b0
void __cdecl RtcSlider::Load(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open rtc performance slider ini file %s\n",
              __FILE__, __LINE__, path);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("RtcSlider"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Invalid header %s in rtc performance slider ini file %s\n",
                  __FILE__, __LINE__, reader.GetHeaderPtr(), path);
            continue;
        }

        while (reader.ReadValue())
        {
            if (reader.IsValue("set"))
            {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          __FILE__, __LINE__, reader.GetLinePtr(), path);
                    continue;
                }
                unsigned nameID = CreateID(reader.GetValueString(0));
                InsertSliderSetting(nameID, reader.GetValueFloat(1), SLIDER_COMPARE_AT_LEAST);
            }
            else if (reader.IsValue("set_less"))
            {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          __FILE__, __LINE__, reader.GetLinePtr(), path);
                    continue;
                }
                unsigned nameID = CreateID(reader.GetValueString(0));
                InsertSliderSetting(nameID, reader.GetValueFloat(1), SLIDER_COMPARE_BELOW);

            }
            else
            {
                // The whole value string.
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Invalid value %s in rtc performance slider ini file %s\n",
                      __FILE__, __LINE__, reader.GetValueString(), path);
            }
        }
    }
}

// An absent name is reported and enabled.
// Retail: 0x0627a5c0
bool __cdecl RtcSlider::IsEnabled(char const* name)
{
    RTCSliderSetting const* setting = FindSliderSetting(CreateID(name));
    if (setting == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              __FILE__, __LINE__, name);
        return true;
    }
    return SettingIsEnabled(*setting);
}

// crc 0 is enabled without a lookup; an absent crc is reported and enabled.
// Retail: 0x0627a660
bool __cdecl RtcSlider::IsEnabled(unsigned long nameCRC)
{
    if (nameCRC == 0)
        return true;
    RTCSliderSetting const* setting = FindSliderSetting(nameCRC);
    if (setting == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name_crc %u\n",
              __FILE__, __LINE__, nameCRC);
        return true;
    }
    return SettingIsEnabled(*setting);
}

// Retail: 0x0627a720
void __cdecl RtcSlider::SetSlider(float value)
{
    s_RTCSliderValue = value;
}

// Retail: 0x0627a730
float __cdecl RtcSlider::GetSlider()
{
    return s_RTCSliderValue;
}

// The two IsEnabled tests written out; an absent name is enabled, so it returns that cap.
// Retail: 0x0627a740
float __cdecl RtcSlider::GetFpsCap()
{
    RTCSliderSetting const* fps20 = FindSliderSetting(CreateID("fps_20_cap"));
    if (fps20 == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              __FILE__, __LINE__, "fps_20_cap");
        return FPS_CAP20;
    }
    if (SettingIsEnabled(*fps20))
        return FPS_CAP20;

    RTCSliderSetting const* fps30 = FindSliderSetting(CreateID("fps_30_cap"));
    if (fps30 == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              __FILE__, __LINE__, "fps_30_cap");
        return FPS_CAP30;
    }
    if (SettingIsEnabled(*fps30))
        return FPS_CAP30;
    return s_DefaultFpsCap;
}

// Retail: 0x0627a890
float __cdecl RtcSlider::GetDefaultFpsCap()
{
    return s_DefaultFpsCap;
}

// Checks nothing.
// Retail: 0x0627a710
bool __cdecl RtcSlider::ValidateSetting(char const* name, char const* fileName)
{
    (void)name;
    (void)fileName;
    return true;
}
