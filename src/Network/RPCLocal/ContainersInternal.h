// The container-serializer helper of Containers.cpp: the zeroing of an equipment wire record.
// Private to rpclocal.
//
// Retail: rpclocal.dll.

#pragma once

#include "Containers.h"

#include <new>


static void RPCContainerInitRecord(RPCEquipWireRecord* record) {
    // All fields are zeroed first, in this order, before the record is filled.
    record->ArchID = 0;
    record->Count = 0;
    record->Health = 0.0f;
    record->ID = 0;
    record->Equipped = 0;
    record->Mission = 0;
    record->HardpointSize = 0;
    record->Hardpoint = nullptr;
}
