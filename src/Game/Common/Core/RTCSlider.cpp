// RtcSlider, the settings that depend on the detail slider of the cutscenes, and the limit of the
// frame rate.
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

// Helpers local to this file.
namespace
{
    // The limit in space, in bases and in cutscenes.
    float s_DefaultFpsCap = 200.0f;
    const float FPS_CAP30 = 30.0f;
    const float FPS_CAP20 = 20.0f;

    const DecompExtended::Key FPS_KEYS[] = {
        DecompExtended::Float("Graphics", "max_fps", &s_DefaultFpsCap, 200.0f,
                            DecompExtended::SIDE_CLIENT, "frames per second",
                            "Frame-rate limit of the client, in space, in bases and in cutscenes. "
                            "The original limits bases and cutscenes to 20 or 30 fps (fps_20_cap "
                            "and fps_30_cap in rtcslider.ini); the decomp ignores these two "
                            "settings.")
            .AtLeast(1.0),
    };

    DecompExtended::Registration s_FpsKeysRegistration(FPS_KEYS);

    float s_RTCSliderValue = 0.0f;
    std::map<unsigned, RTCSliderSetting> s_RTCSliderSettings;

    bool SettingIsEnabled(RTCSliderSetting const& setting)
    {
        if (setting.CompareMode == SLIDER_COMPARE_AT_LEAST)
            return setting.Threshold <= s_RTCSliderValue;
        if (setting.CompareMode == SLIDER_COMPARE_BELOW)
            return s_RTCSliderValue < setting.Threshold;
        return false;
    }

    // Retail: 0x06301640
    RTCSliderSetting const* FindSliderSetting(unsigned nameID)
    {
        std::map<unsigned, RTCSliderSetting>::const_iterator it = s_RTCSliderSettings.find(nameID);
        if (it == s_RTCSliderSettings.end())
            return nullptr;
        return &it->second;
    }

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

// The first value of a name counts.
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
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Invalid value %s in rtc performance slider ini file %s\n",
                      __FILE__, __LINE__, reader.GetValueString(), path);
            }
        }
    }
}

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

// fps_20_cap comes first. A name that rtcslider.ini does not have is on.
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
