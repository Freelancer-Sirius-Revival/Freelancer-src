// The method bodies of CComponentFactory (which creates each component by kind), the
// COMPONENT_SPECS[] table, and the module initialization that registers every factory. Declared in
// ComponentFactory.h.
//
// Retail: alchemy.dll.

#include "ComponentFactory.h"

#include "Shared.h"
#include "Alchemy.h"
#include "FXBasicAppearance.h"
#include "FXRectAppearance.h"
#include "FXPerpAppearance.h"
#include "FXOrientedAppearance.h"
#include "FLDustAppearance.h"
#include "FLBeamAppearance.h"
#include "FXMeshAppearance.h"
#include "FXParticleAppearance.h"
#include "FXEffectArchetype.h"
#include "FXEffectLibrary.h"
#include "FXEffectObject.h"
#include "Emitters.h"
#include "Fields.h"
#include "FXRuntime.h"
#include "GenericFXObjectBase.h"
#include "FXNodeLibrary.h"
#include "Ramp.h"

#include <new>

namespace AlchemyImpl
{
    static const void* const REGISTER_PRIORITY = reinterpret_cast<void*>(0x80000000);

    // Constants local to this file.
    namespace
    {
        // The rows of COMPONENT_SPECS that InitializeAlchemyModule registers before the pools,
        // and the first row registered after them.
        constexpr int ALCHEMY_SPEC_INDEX = 0;
        constexpr int FX_RUNTIME_SPEC_INDEX = 1;
        constexpr int FIRST_LATE_SPEC_INDEX = 2;
    } // namespace

    static IDAComponent* CreateGenericFXLeaf(const char* primaryIID, const char* name);

    IDAComponent* CreateComponent(const ComponentSpec& spec)
    {
        switch (spec.Kind)
        {
        case KIND_ALCHEMY:
            return new (std::nothrow) CAlchemy();
        case KIND_FX_RUNTIME:
            return new (std::nothrow) CFXRuntime();
        case KIND_FX_EFFECT_LIBRARY:
            return new (std::nothrow) CFXEffectLibrary();
        case KIND_FX_EFFECT:
            return new (std::nothrow) CFXEffectObject();
        case KIND_FX_EFFECT_ARCHETYPE:
            return new (std::nothrow) CFXEffectArchetype();
        // The five keyed ramps. Each runs its Initialize right after construction
        // (CComponentFactory::CreateInstance below).
        case KIND_FX_RAMP_SINGLE:
            return static_cast<IRampSingle*>(new (std::nothrow) CRampSingle());
        case KIND_FX_RAMP_COLOR:
            return static_cast<IRampColor*>(new (std::nothrow) CRampColor());
        case KIND_FX_RAMP_SINGLE_RAMP:
            return static_cast<INestedSingleRamp*>(new (std::nothrow) CRampSingleRamp());
        case KIND_FX_RAMP_COLOR_RAMP:
            return static_cast<IRampColorRamp*>(new (std::nothrow) CRampColorRamp());
        case KIND_FX_ANIMATED_SINGLE_RAMP:
            return static_cast<INestedSingleRamp*>(new (std::nothrow) CAnimatedSingleRamp());
        case KIND_FX_ANIMATED_SINGLE:
            // CFXAnimatedSingle backs exactly one interface (IFxAnimatedSingle).
            return new (std::nothrow) CFXAnimatedSingle();
        case KIND_FX_ANIMATED_TRANSFORM:
            // CFXAnimatedTransform backs exactly one interface (IAnimatedTransform).
            return new (std::nothrow) CFXAnimatedTransform();
        case KIND_FX_NODE_LIBRARY:
            return new (std::nothrow) CFXNodeLibrary();
        case KIND_FX_NODE_PROPERTY_SET:
            // FxNode's own property set, made with a reference count of 1.
            return static_cast<IFxNodePropertySet*>(new (std::nothrow) CFXNodeOwnPropertySet());
        case KIND_GENERIC:
            return CreateGenericFXLeaf(spec.PrimaryIID, spec.Name);
        default:
            return nullptr;
        }
    }

    // The KIND_GENERIC names (FxNode, 3 emitters, 7 fields, 8 appearances) each have their
    // own leaf class. Matched by name, not PrimaryIID: the emitters, fields and
    // appearances each share one IID string.
    static IDAComponent* CreateGenericFXLeaf(const char* primaryIID, const char* name)
    {
        if (NameEqual(name, "FxNode"))
            return new (std::nothrow) CFXNode(primaryIID, name);

        if (NameEqual(name, "FxSphereEmitter"))
            return new (std::nothrow) CFXSphereEmitter(primaryIID, name);
        if (NameEqual(name, "FxConeEmitter"))
            return new (std::nothrow) CFXConeEmitter(primaryIID, name);
        if (NameEqual(name, "FxCubeEmitter"))
            return new (std::nothrow) CFXCubeEmitter(primaryIID, name);

        if (NameEqual(name, "FxAirField"))
            return new (std::nothrow) CFXAirField(primaryIID, name);
        if (NameEqual(name, "FxGravityField"))
            return new (std::nothrow) CFXGravityField(primaryIID, name);
        if (NameEqual(name, "FxCollideField"))
            return new (std::nothrow) CFXCollideField(primaryIID, name);
        if (NameEqual(name, "FxRadialField"))
            return new (std::nothrow) CFXRadialField(primaryIID, name);
        if (NameEqual(name, "FxTurbulenceField"))
            return new (std::nothrow) CFXTurbulenceField(primaryIID, name);
        if (NameEqual(name, "FLBeamField"))
            return new (std::nothrow) CFLBeamField(primaryIID, name);
        if (NameEqual(name, "FLDustField"))
            return new (std::nothrow) CFLDustField(primaryIID, name);

        if (NameEqual(name, "FxBasicAppearance"))
            return new (std::nothrow) CFXBasicAppearance(primaryIID, name);
        if (NameEqual(name, "FxParticleAppearance"))
            return new (std::nothrow) CFXParticleAppearance(primaryIID, name);
        if (NameEqual(name, "FxRectAppearance"))
            return new (std::nothrow) CFXRectAppearance(primaryIID, name);
        if (NameEqual(name, "FxPerpAppearance"))
            return new (std::nothrow) CFXPerpAppearance(primaryIID, name);
        if (NameEqual(name, "FxMeshAppearance"))
            return new (std::nothrow) CFXMeshAppearance(primaryIID, name);
        if (NameEqual(name, "FxOrientedAppearance"))
            return new (std::nothrow) CFXOrientedAppearance(primaryIID, name);
        if (NameEqual(name, "FLDustAppearance"))
            return new (std::nothrow) CFLDustAppearance(primaryIID, name);
        if (NameEqual(name, "FLBeamAppearance"))
            return new (std::nothrow) CFLBeamAppearance(primaryIID, name);

        return nullptr;
    }

    // An exact compare with "1.11_IComponentFactory".
    Genresult DACOM_API CComponentFactory::QueryInterface(const char* iid, void** out)
    {
        *out = nullptr;
        if (!Iids::EqualNoNullTest(iid, IID_IComponentFactory))
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API CComponentFactory::Release()
    {
        // The decrement saturates at 0, and the count is set back to 1 before delete.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // A size or name mismatch stores 0 and returns GR_INTERFACE_UNSUPPORTED, and every
    // failure path leaves *instance = 0.
    Genresult DACOM_API CComponentFactory::CreateInstance(ComponentDesc* desc, void** instance)
    {
        const bool aggregation = m_Spec.Kind == KIND_ALCHEMY || m_Spec.Kind == KIND_FX_RUNTIME;
        if (!aggregation && m_Spec.Kind != KIND_FX_NODE_LIBRARY)
            *instance = nullptr;

        const char* requestedName = nullptr;
        if (desc->Size == m_Spec.RequiredSize)
        {
            requestedName = desc->InterfaceName;
        }
        else
        {
            *instance = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        if (!NameEqual(requestedName, m_Spec.Name))
        {
            *instance = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        IDAComponent* object = CreateComponent(m_Spec);
        if (object == nullptr)
        {
            *instance = nullptr;
            return GR_OUT_OF_MEMORY;
        }

        if (m_Spec.Kind == KIND_ALCHEMY)
        {
            CAlchemy* alchemy = static_cast<CAlchemy*>(object);
            AggregatedComponentDesc* aggregate = static_cast<AggregatedComponentDesc*>(desc);
            alchemy->SetController(aggregate->Outer);
            if (aggregate->Outer != nullptr)
                *aggregate->InnerOut = alchemy->InnerUnknown();
            const Genresult initResult = alchemy->Initialize(desc);
            if (initResult != GR_OK)
            {
                if (aggregate->InnerOut != nullptr)
                    *aggregate->InnerOut = nullptr;
                delete alchemy;
                *instance = nullptr;
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_RUNTIME)
        {
            CFXRuntime* runtime = static_cast<CFXRuntime*>(object);
            AggregatedComponentDesc* aggregate = static_cast<AggregatedComponentDesc*>(desc);
            runtime->SetController(aggregate->Outer);
            if (aggregate->Outer != nullptr)
                *aggregate->InnerOut = runtime->InnerUnknown();
            const Genresult initResult = runtime->InitializeFromFactory(desc);
            if (initResult != GR_OK)
            {
                if (aggregate->InnerOut != nullptr)
                    *aggregate->InnerOut = nullptr;
                delete runtime;
                *instance = nullptr;
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_EFFECT_ARCHETYPE || m_Spec.Kind == KIND_FX_EFFECT_LIBRARY)
        {
            // The new archetype's or library's Initialize with the descriptor; a non-zero
            // result destroys the object.
            const Genresult initResult = m_Spec.Kind == KIND_FX_EFFECT_ARCHETYPE
                ? static_cast<IFxEffectArchetype*>(object)->Initialize(desc)
                : static_cast<IFxEffectLibrary*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_EFFECT)
        {
            CFXEffectObject* effect = static_cast<CFXEffectObject*>(object);
            const Genresult initResult = effect->Initialize(desc);
            if (initResult != GR_OK)
            {
                effect->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_RAMP_SINGLE || m_Spec.Kind == KIND_FX_RAMP_COLOR ||
                 m_Spec.Kind == KIND_FX_RAMP_SINGLE_RAMP || m_Spec.Kind == KIND_FX_RAMP_COLOR_RAMP ||
                 m_Spec.Kind == KIND_FX_ANIMATED_SINGLE_RAMP)
        {
            // The ramp factories call the new object's Initialize with the descriptor; a
            // failure destroys the object, *instance = 0 and the code is returned.
            Genresult initResult = GR_OK;
            if (m_Spec.Kind == KIND_FX_RAMP_SINGLE)
                initResult = static_cast<IRampSingle*>(object)->Initialize(desc);
            else if (m_Spec.Kind == KIND_FX_RAMP_COLOR)
                initResult = static_cast<IRampColor*>(object)->Initialize(desc);
            else if (m_Spec.Kind == KIND_FX_RAMP_COLOR_RAMP)
                initResult = static_cast<IRampColorRamp*>(object)->Initialize(desc);
            else
                initResult = static_cast<INestedSingleRamp*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_GENERIC)
        {
            // Every node factory calls the new node's InitializeFromFactory with the creation
            // descriptor: the class's property set is created there. A non-zero result
            // destroys the node and is returned with *instance = 0.
            CGenericFXObjectBase* const node = static_cast<CGenericFXObjectBase*>(object);
            const Genresult initResult =
                node->InitializeFromFactory(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_NODE_PROPERTY_SET)
        {
            // The set's Initialize with the descriptor; a non-zero result destroys the set,
            // *instance = 0 and the result is returned; otherwise *instance = the set, GR_OK.
            CFXNodePropertySet* const set =
                static_cast<CFXNodePropertySet*>(object);
            const Genresult initResult = set->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_ANIMATED_SINGLE)
        {
            // The new FxAnimatedSingle's Initialize (which runs Reset); a non-zero result
            // destroys the object, *instance = 0 and that result is returned.
            const Genresult initResult = static_cast<IFxAnimatedSingle*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }

        if (desc->Size == sizeof(AggregatedComponentDesc) && !aggregation)
        {
            // Non-aggregation private descriptors retain their separate
            // initialization contract; Alchemy/Runtime inner outputs are
            // handled before Initialize above.
            AggregatedComponentDesc* extended = static_cast<AggregatedComponentDesc*>(desc);
            if (extended->InnerOut != nullptr)
                *extended->InnerOut = object;
        }

        *instance = object;
        return GR_OK;
    }

    const ComponentSpec COMPONENT_SPECS[] = {
        {"Alchemy", sizeof(AggregatedComponentDesc), KIND_ALCHEMY, IID_IAlchemy},
        {"FxRuntime", sizeof(AggregatedComponentDesc), KIND_FX_RUNTIME, IID_IFxRuntime},
        {"FxNodeLibrary", sizeof(ComponentDesc), KIND_FX_NODE_LIBRARY, IID_IFxNodeLibrary},
        // The animated transform and the six ramp-family names.
        {"FxAnimatedTransform", sizeof(ComponentDesc), KIND_FX_ANIMATED_TRANSFORM, IID_IAnimatedTransform},
        {"FxAnimatedSingle", sizeof(ComponentDesc), KIND_FX_ANIMATED_SINGLE, IID_IAnimatedSingle},
        {"FxRampSingle", sizeof(ComponentDesc), KIND_FX_RAMP_SINGLE, IID_IRampSingle},
        {"FxRampColor", sizeof(ComponentDesc), KIND_FX_RAMP_COLOR, IID_IRampColor},
        {"FxAnimatedSingleRamp", sizeof(ComponentDesc), KIND_FX_ANIMATED_SINGLE_RAMP, IID_IAnimatedSingleRamp},
        {"FxRampSingleRamp", sizeof(ComponentDesc), KIND_FX_RAMP_SINGLE_RAMP, IID_IRampSingleRamp},
        {"FxRampColorRamp", sizeof(ComponentDesc), KIND_FX_RAMP_COLOR_RAMP, IID_IRampColorRamp},
        {"FxEffectArchetype", sizeof(ComponentDesc), KIND_FX_EFFECT_ARCHETYPE, IID_IFxEffectArchetype},
        {"FxEffect", sizeof(ComponentDesc), KIND_FX_EFFECT, IID_IFxEffect},
        {"FxEffectLibrary", sizeof(ComponentDesc), KIND_FX_EFFECT_LIBRARY, IID_IFxEffectLibrary},
        {"FxNodePropertySet", sizeof(ComponentDesc), KIND_FX_NODE_PROPERTY_SET, IID_IFxNodePropertySet},
        {"FxNode", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxNode},
        {"FxSphereEmitter", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxEmitter},
        {"FxConeEmitter", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxEmitter},
        {"FxCubeEmitter", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxEmitter},
        {"FxAirField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FxGravityField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FxCollideField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FxRadialField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FxTurbulenceField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FLDustField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FLBeamField", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxField},
        {"FxBasicAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FxParticleAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FxRectAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FxPerpAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FxMeshAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FxOrientedAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FLDustAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
        {"FLBeamAppearance", sizeof(ComponentDesc), KIND_GENERIC, IID_IFxAppearance},
    };

    static void RegisterComponent(ICOManager* manager, const ComponentSpec& spec)
    {
        CComponentFactory* factory = new (std::nothrow) CComponentFactory(spec);
        if (factory == nullptr)
            return;
        manager->RegisterComponent(factory, factory->Name(), const_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
    }

    static void RegisterComponent(const ComponentSpec& spec)
    {
        CComponentFactory* factory = new (std::nothrow) CComponentFactory(spec);
        if (factory == nullptr)
            return;
        // The 31 standalone registration functions allocate before acquiring.
        ICOManager* manager = DACOM_Acquire();
        manager->RegisterComponent(factory, factory->Name(), const_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
    }

    // Register Alchemy and FxRuntime before allocating pools. The other factories follow.
    void InitializeAlchemyModule()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager != nullptr)
        {
            RegisterComponent(manager, COMPONENT_SPECS[ALCHEMY_SPEC_INDEX]);
            RegisterComponent(manager, COMPONENT_SPECS[FX_RUNTIME_SPEC_INDEX]);
        }

        ApplyAlchemyINIAndPools(manager);

        const int count = (int)(sizeof(COMPONENT_SPECS) / sizeof(COMPONENT_SPECS[0]));
        for (int index = FIRST_LATE_SPEC_INDEX; index < count; ++index)
        {
            RegisterComponent(COMPONENT_SPECS[index]);
        }
    }

} // namespace AlchemyImpl
