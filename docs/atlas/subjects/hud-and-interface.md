---
title: HUD and interface
summary: Win3D controls, flight HUD, NeuroNet screens, menus and key bindings.
icon: hud
order: 10
guides: [hud-and-interface, flight-hud, dormant-features, base-interiors-and-characters]
---
The client builds menus, base screens, dealers and the nav map from a tree of [[CWin3D]] objects. NeuroNet controls derive from [[CWinControl]], which draws a mesh and its children. The client creates HUD elements derived from [[CHUDItem]] using `hud.ini`. [[CEventHandler]] dispatches commands from the key map.

## Entry points
- [[CWin3D]]: manages the interface tree, mouse capture, hover, drawing and messages.
- [[CWinControl]]: the mesh-backed control every NeuroNet window and button derives from.
- [[CHUDItem]]: the base of the in-flight HUD elements.
- [[CHUD_Status]]: displays the weapon list, repair kit and battery counts.
- [[CHUDTargetableObjects]]: the overlay of target brackets, the aim point and alerts.
- [[CHUD_Maneuvers]]: the manoeuvre bar and its key commands.
- [[CEventHandler]]: registration and dispatch of key commands and input events.
- [[CNNNavMap]]: NeuroNet nav map.
- [[CWinFactory]]: creates a control by class name.

## Modules
- Freelancer: the control tree in `src/Freelancer/Client/Interface`, the HUD in `src/Freelancer/Client/Space/HUD`, the NeuroNet in `src/Freelancer/Client/NeuroNet`, the base screens in `src/Freelancer/Client/GameFlow`.
- imeui: text input with Windows input methods.
- Common: the rich-text display lists the interface draws ([[src/Game/Common/Text/RenderDisplayList.cpp]]).

## Data files
- DATA/INTERFACE/hud.ini [HUD]: the in-flight HUD elements and their layout.
- DATA/INTERFACE/keymap.ini [KeyCmd] [KeyMap]: the key commands and their default keys.
- DATA/INTERFACE/infocardmap.ini [InfocardMapTable]: which infocard belongs to which name.
- DATA/INTERFACE/knowledgemap.ini [KnowledgeMapTable]: what the nav map shows as known.
- DATA/INTERFACE/rollover.ini [RolloverTable]: interface tooltips.
