// The queue of the NeuroNet voice lines, for example "insufficient credits" or "incoming missile".
// They play one after the other.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp.

#pragma once

#include "Common/IDTypes.h"

void NNVoiceInit();

// Starts the next line when the current one has finished.
void NNVoiceTick();

// The queue holds at most four lines. A line that is already in it is ignored. keyBit2 is bit 2 of
// the play key's flags.
void NNVoiceEnqueue(VoiceLineID msgID, bool keyBit2);

void NNVoiceEnqueueByName(const char* name);
