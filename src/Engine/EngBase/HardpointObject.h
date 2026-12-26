// CHardpointObject, the Hardpoint component.
//
// Not standalone: it relies on the types and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class HardpointObject.

#pragma once

#include "EngineObject.h"

struct CHardpointObject : CAggregatedComponent<CHardpointObject, IHardpoint, IEngineComponent>
{
private:
    HardpointMap m_Archetypes;
    IEngine* m_Engine = nullptr;

    // The first hardpoint with the CRC, or null.
    HardpointRecord* FindRecord(ArchetypeIndex archetype, unsigned long crc);

public:
    // IHardpoint, IEngineComponent and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    ~CHardpointObject();

    bool DACOM_API GetHardpoint(ArchetypeIndex handle, const NameKey* key,
                                HardpointInfo* out) override;
    bool DACOM_API AddHardpoint(ArchetypeIndex handle, const NameKey* key,
                                const HardpointInfo* data) override;
    Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback, ArchetypeIndex handle,
                                          void* context) override;
    unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, const NameKey* keyA, InstanceIndex instB,
                                              const NameKey* keyB) override;
    const char* DACOM_API FindHardpoint(ArchetypeIndex handle, const unsigned long* crc) override;
    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;
    int DACOM_API DestroyInstance(InstanceIndex instance) override;
    int DACOM_API UpdateInstance(InstanceIndex instance, float deltaSeconds) override;
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    int DACOM_API Notify(float deltaSeconds) override;
};
