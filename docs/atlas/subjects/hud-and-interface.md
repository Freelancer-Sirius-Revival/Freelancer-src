---
title: HUD and interface
summary: The Win3D control tree of the client, the in-flight HUD elements, the NeuroNet screens of the bases, key commands and the menus.
icon: hud
order: 10
guides: [dormant-features]
---
All of the client's interface is a tree of [[CWin3D]] objects. NeuroNet controls derive from [[CWinControl]], which draws a mesh and its child controls; HUD elements derive from [[CHUDItem]] and are created from `hud.ini`. Key commands arrive as events through [[CEventHandler]] and the key map; the base screens, dealers, nav map and menus are controls of the same tree.

## Start here
- [[CWin3D]]: the root of the interface: the object tree, mouse capture and hover, drawing and messages.
- [[CWinControl]]: the mesh-backed control every NeuroNet window and button derives from.
- [[CHUDItem]]: the base of the in-flight HUD elements.
- [[CHUD_Status]]: the player-status panel: weapon list, repair and battery counts.
- [[CHUDTargetableObjects]]: the overlay of target brackets, the aim point and alerts.
- [[CHUD_Maneuvers]]: the maneuver bar and its key commands.
- [[CEventHandler]]: registration and dispatch of key commands and input events.
- [[CNNNavMap]]: the navigation map of the NeuroNet.
- [[CWinFactory]]: creates a control by class name.

## Where it lives
- Freelancer: the control tree in `src/Freelancer/Client/Interface`, the HUD in `src/Freelancer/Client/Space/HUD`, the NeuroNet in `src/Freelancer/Client/NeuroNet`, the base screens in `src/Freelancer/Client/GameFlow`.
- imeui: text input with Windows input methods.
- Common: the rich-text display lists the interface draws ([[src/Game/Common/Text/RenderDisplayList.cpp]]).

## Data files
- DATA/INTERFACE/hud.ini [HUD]: the in-flight HUD elements and their layout.
- DATA/INTERFACE/keymap.ini [KeyCmd] [KeyMap]: the key commands and their default keys.
- DATA/INTERFACE/infocardmap.ini [InfocardMapTable]: which infocard belongs to which name.
- DATA/INTERFACE/knowledgemap.ini [KnowledgeMapTable]: what the nav map shows as known.
- DATA/INTERFACE/rollover.ini [RolloverTable]: the tool tips of the interface.
