// Declarations of the material animation service: animation data (CImaData), playing
// instances (CImaInstance) and the IMatAnimLibrary component that creates them.
//
// Retail: Shading.dll, MaterialAnimation.

#pragma once

#include "ShadingInternal.h"
#include "DACOM/AggregatedComponent.h"

// Implementations of the animation interfaces declared in Shading/Shading.h.

class CImaData final : public IImaData
{
public:
    CImaData();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    MaKeyBlock* DACOM_API KeyBlock() override;
    void DACOM_API CRCOut(unsigned long* out) override;


    unsigned long NameCRC;
private:
    MaKeyBlock m_Keys;
    unsigned long m_RefCount;
};

class CImaInstance final : public IImaInstance
{
public:
    CImaInstance();
    ~CImaInstance();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void AttachData(CImaData* newData);
    MaKeyBlock* DACOM_API GetKeyBlock() override;
    void DACOM_API ResetTime() override;
    void DACOM_API Tick(float dt) override;
    bool DACOM_API FillUVMatrix(float* out) override;

    CImaInstance* GetNext() const { return m_Next; }
    // Appends the instance to the tick list / takes it out again.
    void LinkInstance();
    void UnlinkInstance();

private:
    CImaData* m_Data;
    float m_Time; // seconds within m_Frame
    unsigned long m_Frame;
    // Links of the tick list.
    CImaInstance* m_Next;
    CImaInstance* m_Prev;
    unsigned long m_RefCount;
};

class CMaterialAnimation;

struct CRCAnimSlot
{
    unsigned long CRC;
    CImaData* Data;
};

class CMaterialAnimation final
    : public CAggregatedComponent<CMaterialAnimation, IMatAnimLibrary, IAggregateComponent>
{
public:
    CMaterialAnimation();
    ~CMaterialAnimation();

    // IMatAnimLibrary and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Initialize() override;
    void* DACOM_API LoadAnimationGroup(IFileSystem* fileSystem) override;
    Genresult DACOM_API UnloadAnimationGroup(void* groupHandle) override;
    Genresult DACOM_API CreateAnimationInstance(int param1, const NameKey* query,
                                                IImaInstance** outInstance) override;
    Genresult DACOM_API TickAnimationInstances(int filter, float dt) override;

private:
    std::vector<CRCAnimSlot> m_CRCMap;

public:
    void StoreData(unsigned long crc, CImaData* data);
};
