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
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    // Returns 1 only for the close button.
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t param3) override;

    // An unknown object shows only its type.
    void ShowObjectInfo(IObjRW* object);

private:
    CWinControl* m_CloseButton;
    CRichTextWin* m_Text;
    CWinControl* m_Title;

private:
    CNNHelp(CNNHelp const&) = delete;
    CNNHelp& operator=(CNNHelp const&) = delete;
};

// Appends the lists whose flag is set. Commodities are listed with their price: those in stock at
// or below good_buy, and those that the base buys at or above good_sell. Ammunition is left out.
// The prices vary at random with the price variance of the base.
void NNHelpAppendBaseGoods(RenderDisplayList* card, unsigned baseID, bool commodities,
                           bool equipment, bool ships);

// [InfoCard] base_commodities, base_equipment and base_ships.
extern bool g_InfoCardBaseCommodities;
extern bool g_InfoCardBaseEquipment;
extern bool g_InfoCardBaseShips;

// By the name of the equipment. A good without equipment has an empty name.
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods);
