// The cargo scan window: an inventory window that lists the cargo of the scanned ship. It is opened
// from the target HUD.
//
// Retail: freelancer.exe, class NN_Scanner.

#pragma once

#include "Interface/EventHandler.h"
#include "NeuroNet/Economy/NNInventory.h"

class CNNScanner : public CNNInventory, public CEventHandler
{
public:
    CNNScanner();
    ~CNNScanner() override;

    bool Create(CWin3D* newParent, void* data) override;
    // Closes the window when the scanner cannot stay open.
    void Update() override;
    // WIN_MSG_HIDE closes the window.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    // INV_SCANNER_PROP_SET_CARGO takes the cargo list in value and the archetype of the ship in
    // extra.
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    // shipArchID is the archetype of the scanned ship. The list is copied.
    void SetCargo(EquipDescList const* cargo, GameArchetypeID shipArchID)
    {
        SetProperty(INV_SCANNER_PROP_SET_CARGO, reinterpret_cast<uintptr_t>(cargo),
                    (uintptr_t)shipArchID);
    }
    void ShowScanner() { SetProperty(INV_SCANNER_PROP_SHOW, 0, 0); }
    bool IsScanner() const override;

    // USER_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

private:
    EquipDescList m_ScannedCargo;

private:
    CNNScanner(CNNScanner const&) = delete;
    CNNScanner& operator=(CNNScanner const&) = delete;
};

// shipArchID is the archetype of the scanned ship. Does nothing when the scanner cannot open now.
void OpenNNScanner(EquipDescList const* cargo, GameArchetypeID shipArchID);
