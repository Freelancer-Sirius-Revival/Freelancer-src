// The information window: what the player knows about the target, or else about the base or system.
//
// Retail: freelancer.exe, class NN_Help.

#pragma once

#include "Interface/WinControl.h"
#include "Common/RenderDisplayList.h"

#include "NeuroNet/Economy/BaseMarket.h"

#include <list>
#include <stddef.h>
#include <stdint.h>

class RenderDisplayList;
class CRichTextWin;
struct IObjRW;

class CNNHelp : public CWinControl
{
public:
    CNNHelp() = default;

    // Shows the target, else the base or the place in space.
    bool Create(CWin3D* newParent, void* data) override;
    // WIN_MSG_HIDE deletes this object.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // An unknown object shows only its type.
    void ShowObjectInfo(IObjRW const* object);

private:
    CWinControl* m_CloseButton = nullptr;
    CRichTextWin* m_Text = nullptr;
    CWinControl* m_Title = nullptr;

private:
    CNNHelp(CNNHelp const&) = delete;
    CNNHelp& operator=(CNNHelp const&) = delete;
};

// Appends the lists whose flag is set, except those that [InfoCard] base_commodities, base_equipment
// and base_ships switch off. Commodities are listed with their price: those in stock at
// or below good_buy, and those that the base buys at or above good_sell. Ammunition is left out.
// The prices vary at random with the price variance of the base.
void NNHelpAppendBaseGoods(RenderDisplayList* card, UniverseBaseID baseID, bool commodities,
                           bool equipment, bool ships);

// By the name of the equipment. A good without equipment has an empty name.
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods);
