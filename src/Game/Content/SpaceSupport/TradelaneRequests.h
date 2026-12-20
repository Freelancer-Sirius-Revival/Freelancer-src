// The trade lane request handlers of the space support controller.
//
// SpaceSupport messages 0x14 / 0x15, free functions taking only the message parameters.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

// SpaceSupport message 0x14.
void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request);

// SpaceSupport message 0x15.
void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release);
