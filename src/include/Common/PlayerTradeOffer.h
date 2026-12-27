// CPlayerTradeOffer, what one player offers in a trade.
//
// Retail: Common.dll, class CPlayerTradeOffer.

#pragma once

#include "Exports.h"
#include "EquipDesc.h"
#include "Common/IDTypes.h"

class COMMON_API CPlayerTradeOffer
{
public:
    CPlayerTradeOffer();
    virtual ~CPlayerTradeOffer();

    GameClientID GetTargetPlayerID() const;
    unsigned long GetMoneyOffered();

    void SetMoneyOffered(unsigned long money);

    bool GetAccepted() const;

    void SetAccepted(bool accepted);

    void SetSourcePlayerID(GameClientID id);

    void SetTargetPlayerID(GameClientID id);

    void SetTargetOffer(CPlayerTradeOffer* offer);

    EquipDescList& GetList();
    GameClientID GetSourcePlayerID() const;
    CPlayerTradeOffer* GetTargetOffer() const;

private:
    GameClientID m_SourcePlayerID;
    GameClientID m_TargetPlayerID;
    CPlayerTradeOffer* m_TargetOffer;
    EquipDescList m_List;
    unsigned long m_MoneyOffered;
    bool m_Accepted;
};
