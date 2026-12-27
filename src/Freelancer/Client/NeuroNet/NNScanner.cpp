// The cargo scan window.
//
// Retail: freelancer.exe, class NN_Scanner.

#include "NNScanner.h"
#include "Resources/StringIDs.h"

#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Interface/UISounds.h"
#include "NNModal.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

namespace
{
    CWinfactory<CNNScanner> s_NNScannerFactory("NN_Scanner");

    bool CanShowScanner()
    {
        if (GetPlayerObjRW() == nullptr)
            return false;
        if (Win3DFindByName("NeuroNetMissionMessage") != nullptr)
            return false;
        if (Win3DFindByName("NN_Trade") != nullptr)
            return false;
        if (NNMainButtonHasActivePanel())
            return false;
        if (g_NNScreenUp)
            return false;
        if (IsClientServerTickPaused())
            return false;
        if (IsLetterboxVisible())
            return false;
        return true;
    }
} // namespace

CNNScanner::CNNScanner()
    : CNNInventory()
{
    m_ScannedCargo.Clear();
}

// Retail: 0x004b6c80
CNNScanner::~CNNScanner()
{
}

// Retail: 0x004b6d40
bool CNNScanner::Create(CWin3D* newParent, void* data)
{
    bool const ok = CNNInventory::Create(newParent, data);
    if (ok)
    {
        BindControls();

        if (m_PlayerTitle != nullptr)
            m_PlayerTitle->SetTextIDs(IDS_SCAN_CARGO);

        if (m_JettisonButton != nullptr)
            m_JettisonButton->Hide();
        if (m_PlayerCash != nullptr)
            m_PlayerCash->Hide();
        if (m_CargoLabel != nullptr)
            m_CargoLabel->Hide();
        if (m_FullCargoBar != nullptr)
        {
            m_FullCargoBar->Hide();
            m_FullCargoBar = nullptr;
        }

        SetMode(NN_FILTER_COMMODITY, true);
    }

    RegisterEvent(USER_CANCEL);
    return ok;
}

// Retail: 0x004b6e30
void CNNScanner::Update()
{
    // ProcessMessage(WIN_MSG_HIDE) deletes this object.
    if (!CanShowScanner())
    {
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return;
    }

    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }

    int rowCount = 0;
    EquipDesc const* selected = nullptr;
    for (EquipDesc const& desc : m_ScannedCargo)
    {
        ItemRow row;
        row.ArchID = desc.ArchID;
        row.Filter = GetItemFilterMode(&desc);
        row.Count = desc.Count;
        bool const isSelected = FillItemRow(&rowCount, row);
        if (selected == nullptr && isSelected)
            selected = &desc;
    }

    GameArchetypeID infoArchID = NO_ARCHETYPE_ID;
    if (m_ShowShipInfoCard)
        infoArchID = m_Ship.ShipArchID;
    else if (selected != nullptr)
        infoArchID = selected->ArchID;
    ShowInfoCard(infoArchID, 0);

    UpdateRowVisibility(rowCount);

    if (rowCount != m_LastRowCount)
    {
        m_SelectedIndex = NO_ROW;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetScrollRange(0, rowCount - 1);

        // The last page stays full.
        if (m_FirstRow != 0
            && (unsigned)(m_FirstRow + NN_INVENTORY_ROWS) > (unsigned)rowCount)
        {
            if ((unsigned)rowCount > (unsigned)NN_INVENTORY_ROWS)
                m_FirstRow = rowCount - NN_INVENTORY_ROWS;
            else
                m_FirstRow = 0;
            if (m_InventoryScroll != nullptr)
                m_InventoryScroll->SetScrollValue(m_FirstRow * 10);
        }

        m_LastRowCount = rowCount;
        Update();
    }

    for (ItemRowControls const& controls : m_Rows)
        controls.Health->HideAndDeactivate();

    if (m_SelectedIndex == NO_ROW)
        m_ShowShipInfoCard = true;
}

// Retail: 0x004b7180
bool CNNScanner::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg == WIN_MSG_HIDE)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_END_SCAN);
        Close();
        return true;
    }
    return CNNInventory::ProcessMessage(msg, value, extra);
}

// Retail: 0x004b7050
intptr_t CNNScanner::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    if (event == WIN_NOTIFY_CLICK && sender == m_CloseButton)
    {
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return 1;
    }
    return CNNInventory::OnControlNotify(event, sender, value);
}

intptr_t CNNScanner::SetProperty(int msg, uintptr_t value, uintptr_t extra)
{
    if (msg == INV_SCANNER_PROP_SET_CARGO)
    {
        m_Ship.ShipArchID = (GameArchetypeID)extra;
        m_ScannedCargo.Clear();
        EquipDescList const* const source = reinterpret_cast<EquipDescList const*>(value);
        if (source != &m_ScannedCargo)
            m_ScannedCargo = *source;
        Update();
    }
    else if (msg == INV_SCANNER_PROP_SHOW)
    {
        ShowAndActivate();
    }

    return CNNInventory::SetProperty(msg, value, extra);
}

// Retail: 0x004b6c50
bool CNNScanner::IsScanner() const
{
    return true;
}

// Retail: 0x004b71c0
bool CNNScanner::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (msgID != USER_CANCEL)
        return false;
    PlayOrRewindUISoundSlot(UI_SOUND_END_SCAN);
    Close();
    return true;
}

// An open panel would refuse the scanner, so it is closed first.
// Retail: 0x004b6b60
void OpenNNScanner(EquipDescList const* cargo, GameArchetypeID shipArchID)
{
    NNMainButtonOnModalOpen();

    if (!CanShowScanner())
        return;

    CWin3D* const created = WinFactoryCreate("NN_Scanner", "NN_Scanner", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNScanner* const window = static_cast<CNNScanner*>(created);

    Vector const position = {0.0f, 0.076f, -1.288f};
    window->SetPosition(&position);

    window->SetCargo(cargo, shipArchID);
    window->ShowScanner();

    PlayOrRewindUISoundSlot(UI_SOUND_BEGIN_SCAN);
}
