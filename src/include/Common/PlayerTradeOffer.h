// CPlayerTradeOffer, what one player offers in a trade.
//
// Retail: Common.dll, class CPlayerTradeOffer.

#pragma once

#include "Exports.h"
#include "EquipDesc.h"

class COMMON_API CPlayerTradeOffer
{
public:
    CPlayerTradeOffer();
    virtual ~CPlayerTradeOffer();

    unsigned int GetTargetPlayerID() const;
    unsigned long GetMoneyOffered();

    void SetMoneyOffered(unsigned long money);

    bool GetAccepted() const;

    void SetAccepted(bool accepted);

    void SetSourcePlayerID(unsigned int id);

    void SetTargetPlayerID(unsigned int id);

    void SetTargetOffer(CPlayerTradeOffer* offer);

    EquipDescList& GetList();
    unsigned int GetSourcePlayerID() const;
    CPlayerTradeOffer* GetTargetOffer() const;

private:
    unsigned int m_SourcePlayerID;
    unsigned int m_TargetPlayerID;
    CPlayerTradeOffer* m_TargetOffer;
    EquipDescList m_List;
    unsigned long m_MoneyOffered;
    bool m_Accepted;
};
