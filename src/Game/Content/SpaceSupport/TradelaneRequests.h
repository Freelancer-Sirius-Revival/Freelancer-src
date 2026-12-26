// Requests of ships to use a trade lane.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

void HandleTradelaneRequest(const pub::Controller::TradelaneRequestMessage* request);

void HandleTradelaneRelease(const pub::Controller::ShipRequestMessage* release);
