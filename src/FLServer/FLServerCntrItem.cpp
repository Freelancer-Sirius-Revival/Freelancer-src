// Implementation of the document's rich-edit container item (declared in FLServerCntrItem.h).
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

// Empty; the work is CRichEditCntrItem's destructor.
// Retail: 0x004066e0
CFLServerCntrItem::~CFLServerCntrItem()
{
}
