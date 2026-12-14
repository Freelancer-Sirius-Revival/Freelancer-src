---
title: Flight, cruise, trade lanes and docking
summary: Steering, cruise, trade lanes, docking and launch.
icon: cruise
order: 5
guides: [system-anatomy, flight-response]
---
The client converts player input into throttle and steering commands for [[CShip]]. The HUD uses the same maneuvers as NPCs. To dock or enter a trade lane, the ship requests a port from the server. Content.dll manages the queues. Common.dll takes over ship motion during lane travel and launch.

## Entry points
- [[CHUD_Maneuvers]]: issues goto, dock, formation and cruise directives from the maneuver bar.
- [[CDockBehavior]]: approach, port requests, docking points and lane entry.
- [[HandleDockRequest]]: handles docking requests and queues ships.
- [[CSrvEqObj::ProcessDockQueue]]: lands a queued ship once it enters the port's docking sphere.
- [[CLaneAction]]: moves a ship between trade lane rings.
- [[CLaunchAction]]: the controller of a ship leaving a dock.
- [[CEEngine]]: the engine with its cruise charge and speed.
- [[CHUDCamera::Update]]: the in-flight camera that reads steering and fire input each frame.

## Modules
- Common: the dock behavior, the lane and launch actions and the engine.
- Content: dock queues, lane requests and the radio lines of stations in `src/Game/Content/SpaceSupport`.
- Server: [[CSrvShip::RequestEvent]] and the system's dock queue.
- Freelancer: the maneuver bar, the cameras and the lane ring effects.

## Data files
- DATA/EQUIPMENT/engine_equip.ini [Engine]: thrust, cruise charge time and cruise speed.
- DATA/constants.ini [EngineEquipConsts]: engine constants.
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [Object]: system objects, including lane rings and docking stations.
- DATA/SOLAR/solararch.ini [Solar]: the docking spheres of each solar model.
