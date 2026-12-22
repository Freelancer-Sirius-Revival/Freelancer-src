// The rich-edit container item of the server's document.
//
// Retail: FLServer.exe, class CFLServerCntrItem.

#include "StdAfx.h"

#include "FLServerCntrItem.h"
#include "FLServerDoc.h"

IMPLEMENT_SERIAL(CFLServerCntrItem, CRichEditCntrItem, 0)

// Retail: 0x004066c0
CFLServerCntrItem::CFLServerCntrItem(REOBJECT* richEditObject, CFLServerDoc* container)
    : CRichEditCntrItem(richEditObject, container)
{
}

// Retail: 0x004066e0
CFLServerCntrItem::~CFLServerCntrItem()
{
}
