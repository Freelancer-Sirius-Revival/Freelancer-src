// The offer box: building its text and buttons and posting the answer to the owner. See
// NNOfferDialog.h.
//
// Retail: freelancer.exe, class NN_OfferDialog.

#include "NNOfferDialog.h"

#include "Common/Fonts/IDsRdl.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "Resources/StringIDs.h"

#include <stdint.h>
#include <wchar.h>

CWinfactory<CNNOfferDialog> g_NNOfferDialogFactory("NN_OfferDialog");

// Constants local to this file.
namespace
{
    char const OFFER_DIALOG_BACKGROUND_MESH[] =
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const OFFER_DIALOG_CLOSE_MESH[] = "Interface\\TextOffer\\x.3db";
    char const OFFER_DIALOG_SELECT_SOUND[] = "ui_select_item";
} // namespace

CNNOfferDialog::CNNOfferDialog()
    : m_Callback(nullptr)
    , m_Context(nullptr)
    , m_SingleButton(0)
    , m_AcceptButton(nullptr)
    , m_AcceptText(nullptr)
    , m_CornerCloseButton(nullptr)
    , m_Title(nullptr)
    , m_OfferText(nullptr)
    , m_DeclineButton(nullptr)
    , m_DeclineText(nullptr)
    , m_CloseButton(nullptr)
    , m_CloseText(nullptr)
{
    // The original leaves the other members to Create / Open, which write them before anything
    // reads them; here they start zeroed.
    g_NNScreenUp = true;
}

// Retail: 0x004a6140
CNNOfferDialog::~CNNOfferDialog()
{
    g_NNScreenUp = false;
}

// Build both sets of buttons. Open chooses which set the offer shows.
// Retail: 0x004a61b0
bool CNNOfferDialog::Create(CWin3D* newParent, void* data)
{
    // newParent is not read: CWin3D::Create gets the window's own m_Parent.
    (void)newParent;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                        "OfferDialogBackground", OFFER_DIALOG_BACKGROUND_MESH, &zero, nullptr,
                        &zero, &zero);

    Vector const titlePosition = {-0.418f, 0.253f, 0.0f};
    m_Title = CreateTextControl("OfferDialogTitle", "PageHeader", &titlePosition, nullptr, 0.839f,
                                0.06f, 1.2f, IDS_NEURAL_NET_PROPERTIES, FONT_ALIGN_CENTER,
                                NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    Vector const textOffset = {-0.4f, 0.181f, 0.0f};
    m_OfferText = CreateRichTextWin("OfferDialogOfferText", 0.785f, 0.34f, &textOffset,
                                    RICH_TEXT_AUTO_SCROLLBAR);

    Vector const buttonExtents = {0.09f, 0.026f, 0.0f};
    Vector const acceptPosition = {-0.142f, -0.21f, 0.0f};
    m_AcceptButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "OfferDialogAcceptButton", OFFER_DIALOG_SELECT_SOUND, &acceptPosition,
        &buttonExtents, IDS_TIP_OFFER_ACCEPT, NO_COMMAND, WIRE_EDGE_DEFAULT);

    Vector const cornerClosePosition = {0.397f, 0.231f, 0.0f};
    Vector const closeExtents = {0.018f, 0.018f, 0.0f};
    m_CornerCloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "OfferDialogCloseButton",
                                        OFFER_DIALOG_CLOSE_MESH, nullptr, OFFER_DIALOG_SELECT_SOUND,
                                        nullptr, &cornerClosePosition, nullptr, &closeExtents,
                                        IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);

    Vector const declinePosition = {0.13f, -0.21f, 0.0f};
    m_DeclineButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "OfferDialogDeclineButton", OFFER_DIALOG_SELECT_SOUND, &declinePosition,
        &buttonExtents, IDS_TIP_OFFER_DECLINE, NO_COMMAND, WIRE_EDGE_DEFAULT);

    Vector const acceptTextPosition = {-0.23f, -0.188f, 0.0f};
    m_AcceptText = CreateTextControl("OfferDialogAcceptText", "ButtonText", &acceptTextPosition,
                                     nullptr, 0.172f, 0.06f, 1.5f, IDS_ACCEPT, FONT_ALIGN_CENTER,
                                     NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    Vector const declineTextPosition = {0.041f, -0.188f, 0.0f};
    m_DeclineText = CreateTextControl("OfferDialogDeclineText", "ButtonText", &declineTextPosition,
                                      nullptr, 0.177f, 0.06f, 1.5f, IDS_DECLINE, FONT_ALIGN_CENTER,
                                      NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    Vector const closePosition = {0.0f, -0.21f, 0.0f};
    m_CloseButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "OfferDialogClose2Button", OFFER_DIALOG_SELECT_SOUND, &closePosition,
        &buttonExtents, IDS_TIP_CLOSE_THE_WINDOW, NO_COMMAND, WIRE_EDGE_DEFAULT);

    Vector const closeTextPosition = {-0.09f, -0.19f, 0.0f};
    m_CloseText = CreateTextControl("OfferDialogCloseText", "ButtonText", &closeTextPosition,
                                    nullptr, 0.179f, 0.06f, 1.5f, IDS_CLOSE, FONT_ALIGN_CENTER,
                                    NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    Vector const windowPosition = {0.0f, 0.0f, -1.288f};
    SetPosition(&windowPosition);

    RegisterEvent(USER_CANCEL);

    // CWin3D::Create with the window's own parent.
    return CWin3D::Create(m_Parent, data);
}

// Both close buttons report the same answer as Decline to the owner.
// Retail: 0x004a6590
intptr_t CNNOfferDialog::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // Nothing reaches WinControl's switch.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    if (a == reinterpret_cast<uintptr_t>(m_CornerCloseButton) ||
        a == reinterpret_cast<uintptr_t>(m_DeclineButton) ||
        a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        if (m_Callback != nullptr)
            m_Callback(m_Context, 1);
        return 1;
    }
    if (a != reinterpret_cast<uintptr_t>(m_AcceptButton))
        return 0;
    if (m_Callback != nullptr)
        m_Callback(m_Context, 0);
    return 1;
}

// Cancel declines an offer unless Accept is the only button.
// Retail: 0x004a6600
bool CNNOfferDialog::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return false;
    if (m_SingleButton != 0)
        return false;
    if (m_Callback != nullptr)
        m_Callback(m_Context, 1);
    return true;
}

// Reveal the places named in the offer, except for bribes, before formatting the text.
// Retail: 0x004a6630
void CNNOfferDialog::Open(OfferDialogType type, FmtStr const* text, bool inSingleButton,
                         NNOfferDialogCallback inCallback, void* inContext)
{
    // Every offer type but OFFER_DIALOG_BRIBE marks the text's places known.
    if (type != OFFER_DIALOG_BRIBE)
        KnowledgeMapRevealFmtStr(text);
    m_Context = inContext;
    m_Callback = inCallback;

    // Retail's clone-into-list idiom: the list takes a clone of a clone, the first is deleted.
    text->Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    RenderDisplayList body;
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        RdlAppendClone(body, style);
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          body, false);
    m_OfferText->SetScrollOrigin(0, 0);
    m_OfferText->ClearContent();
    m_OfferText->AppendContent(body);

    // A stack table; type is not range-checked.
    unsigned const titleIDs[5] = {0x546, 0x650, 0x547, 0x651, 0x651};
    m_Title->SetProperty(TEXT_PROP_SET_IDS, titleIDs[type], 0);

    // Any other type leaves the buttons alone.
    if (type == OFFER_DIALOG_MISSION || type == OFFER_DIALOG_INFO_OFFER || type == OFFER_DIALOG_BRIBE)
    {
        m_CloseButton->HideAndDeactivate();
        m_CloseText->HideAndDeactivate();
        m_AcceptButton->ShowAndActivate();
        m_AcceptText->ShowAndActivate();
        m_DeclineButton->ShowAndActivate();
        m_DeclineText->ShowAndActivate();
    }
    else if (type == OFFER_DIALOG_RUMOR || type == OFFER_DIALOG_INFO)
    {
        m_AcceptButton->HideAndDeactivate();
        m_AcceptText->HideAndDeactivate();
        m_DeclineButton->HideAndDeactivate();
        m_DeclineText->HideAndDeactivate();
        m_CloseButton->ShowAndActivate();
        m_CloseText->ShowAndActivate();
    }

    // A single button: Accept moves to {0, -0.21, 0} (WIN_PROP_GET_OFFSET reads the old offset,
    // WIN_PROP_OFFSET sets the new) and its text by the same amount. Each difference and sum is stored as a float.
    if (!inSingleButton)
        return;

    m_DeclineButton->HideAndDeactivate();
    m_DeclineText->HideAndDeactivate();
    m_CornerCloseButton->HideAndDeactivate();
    m_SingleButton = 1;

    Vector acceptOld;
    m_AcceptButton->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&acceptOld), 0);
    Vector const acceptNew = {0.0f, -0.21f, 0.0f};
    m_AcceptButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&acceptNew), 0);
    float const deltaZ = acceptNew.z - acceptOld.z;
    float const deltaY = acceptNew.y - acceptOld.y;
    float const deltaX = acceptNew.x - acceptOld.x;

    Vector textOld;
    m_AcceptText->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&textOld), 0);
    Vector const textNew = {deltaX + textOld.x, textOld.y + deltaY, textOld.z + deltaZ};
    m_AcceptText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&textNew), 0);
}
