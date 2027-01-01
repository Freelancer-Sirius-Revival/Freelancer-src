---
title: Flight, cruise, trade lanes and docking
summary: Steering, cruise, trade lanes, docking and launch.
icon: cruise
order: 5
guides: [system-anatomy, flight-response, launching-from-a-base]
---
The client converts player input into throttle and steering commands for [[CShip]]. The manoeuvre bar issues the same behaviours that NPCs use. To dock or enter a trade lane, the ship requests a port from the server, and Content.dll answers the request or queues the ship when the dock is busy. During lane travel and launch, physics controllers in Common.dll move the ship.

## Entry points
- [[CHUD_Maneuvers]]: issues goto, dock, formation and cruise directives from the manoeuvre bar.
- [[CDockBehavior]]: approach, port requests, docking points and lane entry.
- [[HandleDockRequest]]: selects a terminal for a docking request and queues the ship when the terminal is busy.
- [[CSrvEqObj::ProcessDockQueue]]: docks a queued ship once it enters the port's docking sphere.
- [[CLaneAction]]: moves a ship between trade lane rings.
- [[CLaunchAction]]: steers a departing ship clear of the dock.
- [[CEEngine]]: tracks cruise charging and transitions into and out of cruise.
- [[CHUDCamera::Update]]: reads steering and fire input each frame.

## Modules
- Common: the dock behaviour, the lane and launch actions and the engine.
- Content: dock queues, lane requests and the radio lines of stations in `src/Game/Content/SpaceSupport`.
- Server: [[CSrvShip::RequestEvent]] and the system's dock queue.
- Freelancer: the manoeuvre bar, the cameras and the lane ring effects.

## Data files
- DATA/EQUIPMENT/engine_equip.ini [Engine]: thrust, drag, `cruise_charge_time` and `cruise_speed` for each engine.
- DATA/constants.ini [EngineEquipConsts]: `CRUISE_ACCEL_TIME` applies to all ships, `CRUISING_SPEED` to engines without `cruise_speed`.
- DATA/UNIVERSE/SYSTEMS/LI01/li01.ini [Object]: system objects, including lane rings and docking stations.
- DATA/SOLAR/solararch.ini [Solar]: the docking spheres of each solar model.
