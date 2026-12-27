// CPlayerTradeOffer, what one player offers in a trade.
// Retail: Common.dll, class CPlayerTradeOffer.

#include "Common/PlayerTradeOffer.h"

// Retail: 0x0631d8a0
CPlayerTradeOffer::CPlayerTradeOffer()
    : m_SourcePlayerID(NO_CLIENT_ID)
    , m_TargetPlayerID(NO_CLIENT_ID)
    , m_TargetOffer(nullptr)
    , m_MoneyOffered(0)
    , m_Accepted(false)
{
}

// Retail: 0x0631d8e0
CPlayerTradeOffer::~CPlayerTradeOffer()
{
}

unsigned long CPlayerTradeOffer::GetMoneyOffered()
{
    return m_MoneyOffered;
}

// Retail: 0x0631d950
void CPlayerTradeOffer::SetMoneyOffered(unsigned long money)
{
    m_MoneyOffered = money;
}

// Retail: 0x0631d620
bool CPlayerTradeOffer::GetAccepted() const
{
    return m_Accepted;
}

// Retail: 0x0631d960
void CPlayerTradeOffer::SetAccepted(bool accepted)
{
    m_Accepted = accepted;
}

// Retail: 0x06309b30
void CPlayerTradeOffer::SetSourcePlayerID(GameClientID id)
{
    m_SourcePlayerID = id;
}

GameClientID CPlayerTradeOffer::GetTargetPlayerID() const
{
    return m_TargetPlayerID;
}

// Retail: 0x0631d940
void CPlayerTradeOffer::SetTargetPlayerID(GameClientID id)
{
    m_TargetPlayerID = id;
}

// Retail: 0x06332f40
void CPlayerTradeOffer::SetTargetOffer(CPlayerTradeOffer* offer)
{
    m_TargetOffer = offer;
}

// Retail: 0x06261dc0
EquipDescList& CPlayerTradeOffer::GetList()
{
    return m_List;
}

// Retail: 0x062d1ad0
GameClientID CPlayerTradeOffer::GetSourcePlayerID() const
{
    return m_SourcePlayerID;
}

// Retail: 0x0629fb90
CPlayerTradeOffer* CPlayerTradeOffer::GetTargetOffer() const
{
    return m_TargetOffer;
}
