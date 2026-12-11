---
title: Flight, cruise, trade lanes and docking
summary: Steering a ship, the cruise engine, riding a trade lane, docking at stations and gates and launching again.
icon: cruise
order: 5
guides: [system-anatomy]
---
Flying is input on the client turned into throttle and steering of the player's [[CShip]], which the engine and steering controllers apply. The maneuvers of the HUD give the player's ship the same behaviors NPCs fly: docking and lane entry are dock behaviors that ask the server for a port; Content answers from its dock queues, and lane rides and launches are actions of Common.dll that take over the physics.

## Start here
- [[CHUD_Maneuvers]]: the maneuver bar: goto, dock, formation and cruise as directives of the player's ship.
- [[CDockBehavior]]: the dock behavior: approach, request, dock points and lane entry.
- [[HandleDockRequest]]: Content's answer to a dock request and its queue of waiting ships.
- [[CSrvEqObj::ProcessDockQueue]]: the station's bay that lands a ship inside its docking sphere.
- [[CLaneAction]]: the controller that carries a ship from ring to ring of a trade lane.
- [[CLaunchAction]]: the controller of a ship leaving a dock.
- [[CEEngine]]: the engine with its cruise charge and speed.
- [[CHUDCamera::Update]]: the in-flight camera that reads steering and fire input each frame.

## Where it lives
- Common: the dock behavior, the lane and launch actions and the engine.
- Content: dock queues, lane requests and the radio lines of stations in `src/Game/Content/SpaceSupport`.
- Server: [[CSrvShip::RequestEvent]] and the system's dock queue.
- Freelancer: the maneuver bar, the cameras and the lane ring effects.

## Data files
- DATA/EQUIPMENT/engine_equip.ini [Engine]: thrust, cruise charge time and cruise speed.
- DATA/constants.ini [EngineEquipConsts]: engine constants.
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [Object]: the solars of a system, lane rings and docking stations among them.
- DATA/SOLAR/solararch.ini [Solar]: the docking spheres of each solar model.
