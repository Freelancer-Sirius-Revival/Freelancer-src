// The text under the crosshair while the cruise engine charges.
//
// Retail: freelancer.exe, class HUD_CruiseProgress.

#include "HUD_CruiseProgress.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stdint.h>
#include <wchar.h>

namespace
{
    bool s_ShowChargeText = true;

    const DecompExtended::Key CRUISE_PROGRESS_KEYS[] = {
        DecompExtended::Bool("CruiseProgress", "show_charge_text", &s_ShowChargeText, true,
                           DecompExtended::SIDE_CLIENT,
                           "Shows the cruise engine's countdown and charge percentage under the "
                           "crosshair."),
    };

    DecompExtended::Registration s_CruiseProgressKeysRegistration(CRUISE_PROGRESS_KEYS);
} // namespace

// Retail: 0x004d5bd0
CHUD_CruiseProgress::CHUD_CruiseProgress(INIReader& /*reader*/)
    : m_CruiseProgressText(nullptr)
    , m_Charging(false)
{
    m_ChargingCaption[0] = 0;
    m_CountdownCaption[0] = 0;
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_CruiseProgress");
    Flags &= ~WIN3D_ACTIVE;
    ClassName = "HUD_CruiseProgress";
}

// Retail: 0x004d5d40
CHUD_CruiseProgress::~CHUD_CruiseProgress()
{
}

// Retail: 0x004d5db0
bool CHUD_CruiseProgress::Create(CWin3D* newParent, void* data)
{
    const Vector textPos = {-0.243f, -0.263f, 0.0f};
    m_CruiseProgressText = CreateTextControl("CruiseProgressText", "SubHeader", &textPos, nullptr,
                                             0.485f, 0.04f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                             TEXT_ANCHOR_TOP_LEFT);

    FontString* const text = m_CruiseProgressText->GetFontString();
    text->EnableMultiLine();

    SetOffset(0.0f, 0.0f, -1.0f);

    GetIDsStringWWithRawFallback(IDS_CRUISE_ENGINE_CHARGING_WEAPONS_OFF, m_ChargingCaption, CAPTION_CAPACITY);
    GetIDsStringWWithRawFallback(IDS_CRUISE_DISRUPTED, m_CountdownCaption, CAPTION_CAPACITY);

    return CWin3D::Create(newParent, data);
}

// Retail: 0x004d6100
void CHUD_CruiseProgress::Update()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    CWin3D::Update();
}

// Retail: 0x004d6140
void CHUD_CruiseProgress::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// Shows the seconds until the charging starts after a disruption, then the percentage.
// Retail: 0x004d5eb0
void CHUD_CruiseProgress::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    const IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    if (!GetClientMouseCursorDrawFlag())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject());
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    const CEqObj* const ship = static_cast<CEqObj*>(object);
    const CEEngine* const engine = CEEngine::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
    {
        return;
    }

    if (!s_ShowChargeText || !engine->IsCruiseEngaged())
    {
        m_Charging = false;
        return;
    }

    const float chargeTime = engine->EngineArch()->CruiseChargeTime;
    if (chargeTime == 0.0f)
    {
        return;
    }
    const float elapsed = engine->GetCruiseChargeTimeElapsed();
    const float ratio = elapsed / chargeTime;

    CNNTextControl* const text = m_CruiseProgressText;
    wchar_t line[60];

    if (ratio < 0.0f)
    {
        m_Charging = false;
        text->SetCachedDraw(false, false);
        text->SetColourOverride(g_NNPaletteRed, true);
        const int seconds = (int)ceilf(-elapsed);
        // No '%' at the end: the CRT rejects an incomplete conversion.
        swprintf(line, sizeof(line) / sizeof(line[0]), L"%s - %d", m_CountdownCaption, seconds);
        text->SetText(line);
        text->Draw();
        return;
    }

    if (ratio >= 1.0f)
        return;

    text->SetCachedDraw(true, !m_Charging);
    m_Charging = true;
    text->SetColourOverride(g_NNPaletteCyan, true);
    const int percent = (int)(ratio * 100.0 + 0.5);
    swprintf(line, sizeof(line) / sizeof(line[0]), L"%s - %d%%", m_ChargingCaption, percent);
    text->SetText(line);
    text->Draw();
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_CruiseProgress> s_HUDCruiseProgressFactory("CruiseProgress");
} // namespace
