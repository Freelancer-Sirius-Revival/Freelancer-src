// Requests of ships to use a trade lane.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request);

void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release);
