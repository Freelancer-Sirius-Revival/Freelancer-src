// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp and ImpFxAppearance.cpp.

#include "GenericFXObjectBase.h"

#include "Shared.h"
#include "Ramp.h"

#include <cstring>

namespace AlchemyImpl
{
    // Types and helpers local to this file.
    namespace
    {
        const unsigned long NODE_LIFE_SPAN_HASH = 0xF27FDE7D;
        const unsigned long NODE_TRANSFORM_HASH = 0xE13A59A1;

        const NodePropertyRow NODE_PROPERTY_ROWS[] = {
            {"Node_ClassName", NODE_CLASS_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"Node_Name", NODE_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"Node_LifeSpan", NODE_LIFE_SPAN_HASH, FX_PROP_FLOAT, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Node_Transform", NODE_TRANSFORM_HASH, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
    } // namespace

    // ---- FXHashedName ----

    FXHashedName::FXHashedName() : Hash(HashNameCRC(nullptr)), Buffer(nullptr), Length(0), Capacity(0)
    {
    }

    FXHashedName::~FXHashedName()
    {
        ReleaseBuffer();
    }

    void FXHashedName::ReleaseBuffer()
    {
        // The destructor of CFXNodePropertySet releases the names first.
        if (!m_BufferReleased)
        {
            delete[] Buffer;
            m_BufferReleased = true;
        }
    }

    // Retail: 0x06209c50
    void FXHashedName::Assign(const char* text)
    {
        if (text == nullptr)
        {
            delete[] Buffer;
            Buffer = nullptr;
            Capacity = 0;
            Length = 0;
        }
        else if (text != Buffer)
        {
            Length = (unsigned long)std::strlen(text);
            if (!((long)Length < (long)Capacity))
            {
                delete[] Buffer;
                Buffer = new char[Length + 1];
                Capacity = Length;
            }
            std::memcpy(Buffer, text, Length + 1);
        }
        Hash = HashNameCRC(Buffer);
    }

    // Retail: 0x0623f7b0
    CFXNodePropertySet::CFXNodePropertySet() : m_Transform(nullptr), m_LifeSpan(3.0f)
    {
        m_Transform = new CFXAnimatedTransform();
        m_Transform->Reset();
        m_Name.Assign(nullptr);
    }

    // Retail: 0x06212ec0
    CFXNodePropertySet::~CFXNodePropertySet()
    {
        ReleaseDescriptorSlot(m_Transform);
    }

    IDAComponent* CFXNodePropertySet::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, PrimaryIID()) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
            return this;
        return nullptr;
    }

    const char* CFXNodePropertySet::PrimaryIID() const
    {
        return IID_IFxNodePropertySet;
    }

    const char* CFXNodeOwnPropertySet::PrimaryIID() const
    {
        return IID_IFxNode;
    }

    // Retail: 0x06243ff0
    CFXAppearancePropertySet::CFXAppearancePropertySet()
        : EffectScaleRamp(nullptr)
    {
        MakeRampSingleRamp(1.0f, &EffectScaleRamp);
    }

    CFXAppearancePropertySet::~CFXAppearancePropertySet()
    {
        ReleaseDescriptorSlot(EffectScaleRamp);
    }

    // The values are those of every billboard class; its BuildDescriptor adds the ramps.
    CAppearanceRampDescriptor::CAppearanceRampDescriptor()
        : Flags(0), TextureCRC(0), AlphaRamp(nullptr), ColorRamp(nullptr),
          PrimarySizeRamp(nullptr), TexFrameRamp(nullptr), AxisOverrideRamp(nullptr),
          FrameRamp(nullptr), CommonTexFrameRamp(nullptr), LocalTransform(nullptr)
    {
        BlendInfo[0] = D3DBLEND_SRCALPHA;
        BlendInfo[1] = D3DBLEND_ONE;
    }

    CAppearanceRampDescriptor::~CAppearanceRampDescriptor()
    {
        ReleaseDescriptorSlot(AlphaRamp);
        ReleaseDescriptorSlot(ColorRamp);
        ReleaseDescriptorSlot(PrimarySizeRamp);
        ReleaseDescriptorSlot(TexFrameRamp);
        ReleaseDescriptorSlot(AxisOverrideRamp);
        ReleaseDescriptorSlot(FrameRamp);
        ReleaseDescriptorSlot(CommonTexFrameRamp);
        ReleaseDescriptorSlot(LocalTransform);
    }

    // Retail: 0x0622f550
    CFXParticleAppearancePropertySet::CFXParticleAppearancePropertySet() : m_Flags(0)
    {
        m_LifeName.Assign("");
        m_DeathName.Assign("");
    }

    // Retail: 0x06224710
    CFXMeshAppearancePropertySet::CFXMeshAppearancePropertySet()
        : MeshID(0), UseParticleTransform(0), ParticleTransform(nullptr)
    {
        MeshName.Assign("");
        ParticleTransform = new CFXAnimatedTransform();
    }

    CFXMeshAppearancePropertySet::~CFXMeshAppearancePropertySet()
    {
        ReleaseDescriptorSlot(ParticleTransform);
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropBool(unsigned long /*Hash*/, unsigned char* /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropBool(unsigned long /*Hash*/, unsigned char /*Value*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropInt(unsigned long /*Hash*/, unsigned long* /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropInt(unsigned long /*Hash*/, unsigned long /*Value*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623faf0
    Genresult DACOM_API CFXNodePropertySet::GetPropFloat(unsigned long hash, float* out)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_LifeSpan;
        return GR_OK;
    }

    // Retail: 0x0623fb20
    Genresult DACOM_API CFXNodePropertySet::SetPropFloat(unsigned long hash, float value)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        m_LifeSpan = value;
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropPair(unsigned long /*Hash*/, unsigned long* /*Out2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropPair(unsigned long /*Hash*/,
                                                const unsigned long* /*In2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropColorRamp(unsigned long /*Hash*/, IRampColor** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropSingleRamp(unsigned long /*Hash*/,
                                                      IRampSingle** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropAnimatedSingle(unsigned long /*Hash*/,
                                                          IFxAnimatedSingle** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623f9a0
    Genresult DACOM_API CFXNodePropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == NODE_NAME_HASH)
        {
            *out = m_Name.Buffer;
            return GR_OK;
        }
        if (hash == NODE_CLASS_NAME_HASH)
        {
            *out = m_ClassName.Buffer;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // The class name is read-only.
    // Retail: 0x0623f9e0
    Genresult DACOM_API CFXNodePropertySet::SetPropName(unsigned long hash, const char* text)
    {
        if (hash == NODE_NAME_HASH)
        {
            m_Name.Assign(text);
            return GR_OK;
        }
        if (hash == NODE_CLASS_NAME_HASH)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "You can't set class name!!\n");
            return GR_GENERIC;
        }
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropColorRampRamp(unsigned long /*Hash*/,
                                                         IRampColorRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropSingleRampRamp(unsigned long /*Hash*/,
                                                          INestedSingleRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropAnimatedSingleRamp(unsigned long /*Hash*/,
                                                              INestedSingleRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623fb50
    Genresult DACOM_API CFXNodePropertySet::GetPropTransform(unsigned long hash, IAnimatedTransform** out)
    {
        if (hash != NODE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_Transform;
        (*out)->AddRef();
        return GR_OK;
    }

    // Retail: 0x0623f960
    int DACOM_API CFXNodePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                     void* context)
    {
        return WalkPropertyRows(NODE_PROPERTY_ROWS, callback, context);
    }

    Genresult DACOM_API CFXNodePropertySet::SetInstanceName(const char* text)
    {
        m_Name.Assign(text);
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceName(const char** out)
    {
        *out = m_Name.Buffer;
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceNameHash(unsigned long* out)
    {
        *out = m_Name.Hash;
        return GR_OK;
    }

    // Retail: 0x0623f920
    int CFXNodePropertySet::WalkPropertyRows(const NodePropertyRow* rows,
                                               NodePropertyRowCallback callback, void* context)
    {
        const NodePropertyRow* row = rows;
        while (row->Hash != 0)
        {
            const int result = callback(row, context);
            if (result != 0)
                return result;
            row += 1;
        }
        return 0;
    }

    // Retail: 0x06244330
    Genresult DACOM_API CFXAppearancePropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                        INestedSingleRamp** out)
    {
        if (hash != APPEARANCE_LOD_CURVE_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = EffectScaleRamp;
        (*out)->AddRef();
        return GR_OK;
    }
} // namespace AlchemyImpl
