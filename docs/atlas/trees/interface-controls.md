---
title: The controls of the interface
summary: CWinControl and the NeuroNet, HUD and page controls of freelancer.exe: buttons, text, rich text, scroll bars, the dealer and trade screens, dialogs and the HUD panels.
icon: ui
root: CWinControl
subjects: [hud-and-interface, economy-and-trading]
---
[[CWinControl]] is the control of the client's [[CWin3D]] tree that draws a mesh and owns child controls. The NeuroNet windows, the HUD panels and the widgets of the menu pages all derive from it; each window builds its children in `Create` and answers messages from them.

## Classes
- [[CWinControl]] (ui): the base: a Win3D with a mesh, hardpoints for child controls, position and the creation of children.
- [[CBaseRichTextWin]] (ui): adds rich text: lays a display list out into a memory surface and draws it as an image.
- [[CRichTextWin]] (ui): a rich text window with its text set from outside.
- [[CMsgWin]] (network): the chat message window.
- [[CRichTextEditWin]] (ui): adds the keys and caret of an editable rich text.
- [[CChatTextInputDisplay]] (network): the chat input line: target selection and sending the typed text.
- [[CUITextEdit]] (ui): the edit field of the menu pages.
- [[CUIRichTextWin]] (ui): the rich text widget of the menu pages.
- [[CUITextMsgButton]] (ui): the text button of the menu pages.
- [[CUIFastTable]] (ui): a rich text surface laid out as a grid of cells, with dragging of row and column edges.
- [[CUIScrollTable]] (ui): the grid with a scroll bar.
- [[CBlockingDialog]] (ui): blocks input while the client waits for the server.
- [[CCargoBarControl]] (cargo): the bar that shows how full the hold is.
- [[CChatControl]] (network): the chat panel with its broadcast and private lists.
- [[CHUDTargetBase]] (hud): adds a private 3D view of one object, the sub-target pick and its tool tip.
- [[CHUDTarget]] (hud): the target panel: the target's view, name, sub-target and action buttons.
- [[CHUD_Status]] (hud): the player's panel: weapon list, repair and battery counts and the firing of weapon groups.
- [[CHUDTargetableObjects]] (hud): the overlay of brackets, waypoints, lead markers, reticle and alerts, and the cursor pick.
- [[CHUD_ContactList]] (hud): the contact list: icon, range and name per scanned object.
- [[CHUD_Core]] (hud): the gauges: power, shield and hull bars, speed and thrust.
- [[CHUD_CruiseProgress]] (cruise): the cruise charge under the crosshair.
- [[CHUD_DamageIndicator]] (shield): the edge sprites that flash on the side a hit came from.
- [[CHUD_Maneuvers]] (hud): the maneuver bar and its key commands.
- [[CHUD_Waypoint]] (mission): the waypoint solar the player flies to.
- [[CLoadingProgressBar]] (ui): the progress bar of the loading screen.
- [[CMissionLogMoveToNNWindow]] (mission): the story-star icon sliding to the mission log button.
- [[CMissionLogMoveFromNNWindow]] (mission): the same icon sliding back out.
- [[CMissionObjectiveWindow]] (mission): the fading banner with the current objective.
- [[CNNArrivalText]] (ui): the caption of base and system that types itself out on arrival.
- [[CNNButtonControl]] (ui): the button: states, sounds, tool tip and input.
- [[CNNRichTextButtonControl]] (ui): a button made by its own factory name, with nothing added.
- [[CNNToggleButtonControl]] (ui): adds a second state with its own mesh, tool tip and sound.
- [[CNNCommodityByBase]] (economy): which bases buy and sell a commodity, and at what price.
- [[CNNConfirm]] (ui): the yes / no box.
- [[CNNError]] (ui): the error box with its own message loop.
- [[CNNExit]] (ui): the quit confirmation.
- [[CNNGroupControl]] (network): group invites and trade requests.
- [[CNNHelp]] (ui): the information window and the base goods of an info card.
- [[CNNInventory]] (cargo): the inventory: item rows, filters, info card, equipping and jettison; the base of the dealers.
- [[CNNDealer]] (economy): adds the dealer's market list, sorting, buy limits and the ship purchase.
- [[CNNScanner]] (ai): the cargo scan window.
- [[CNNLoadSave]] (save): the load and save window.
- [[CNNMainButton]] (ui): the NeuroNet bar with its slide-out and the panels it opens.
- [[CNNMissionMessage]] (mission): the scan notice and mission pop-up.
- [[CNNMissionVendor]] (mission): the mission board.
- [[CNNNavMap]] (atlas): the navigation map of systems and the universe.
- [[CNNNetworkOperation]] (network): the notice while the client waits for the server.
- [[CNNNews]] (mission): the news vendor with its ticker.
- [[CNNOfferDialog]] (ui): an offer box that posts its answer to its owner.
- [[CNNPause]] (ui): the pause window.
- [[CNNPlayerInfo]] (pilot): the player's statistics and faction standings.
- [[CNNPreferences]] (ui): the options: pages, key map and performance settings.
- [[CNNPrompt]] (ui): the prompt box with text entry.
- [[CNNRepair]] (ship): the repair list of hull and equipment.
- [[CNNShipTrader]] (ship): the ship dealer.
- [[CNNStaticControl]] (ui): a static mesh.
- [[CNNStoryStar]] (mission): the mission log window.
- [[CNNTextControl]] (ui): a text label: font, text and input.
- [[CNNEditControl]] (ui): adds typing, as in the quantity fields of dealer and inventory.
- [[CNNTrade]] (economy): the trade between two players: both cargo lists and the offer.
- [[CNavBar]] (station): the hotspot bar of a base: rooms, services and its slide and scale.
- [[CScrollControl]] (ui): the NeuroNet mesh scroll bar.
- [[CServerFilterDialog]] (server): the filter box of the server list.
- [[CShipViewControl]] (ship): the rotating ship preview with mounted equipment and hardpoint markers.
- [[CUIShipViewControl]] (ship): the ship preview widget of the menu pages.
- [[CUIScroll]] (ui): the scroll bar of the menu pages.
- [[CUICycle]] (ui): the same object drawn as two arrows that step a value.
- [[CWireStaticControl]] (ui): a wire box: drawing and blinking.
- [[CWireButtonControl]] (ui): adds the hit test and states of a button.
- [[CRichTextWireButtonControl]] (ui): a wire button with a rich text caption.
