// The module initialization: registers the factory of every component and makes the particle pools.
// Declared in ComponentFactory.h.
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

#include "DACOM/DacomComponentFactory.h"

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        template <class ComponentType, class InterfaceType, class DescriptorType = ComponentDesc>
        void RegisterFactory(const char* name)
        {
            RegisterComponentFactory<CComponentFactoryOf<ComponentType, InterfaceType, DescriptorType>>(
                name, DACOM_REGISTER_PRIORITY_HIGHER);
        }

        template <class NodeType>
        void RegisterNodeFactory(const char* name)
        {
            RegisterFactory<NodeType, IGenericFx>(name);
        }
    } // namespace

    void InitializeAlchemyModule()
    {
        RegisterFactory<CAlchemy, IAlchemy, AggregatedComponentDesc>("Alchemy");
        RegisterFactory<CFXRuntime, IFxRuntime, AggregatedComponentDesc>("FxRuntime");

        ApplyAlchemyINIAndPools();

        RegisterFactory<CFXNodeLibrary, IFxNodeLibrary>("FxNodeLibrary");
        RegisterFactory<CFXAnimatedTransform, IAnimatedTransform>("FxAnimatedTransform");
        RegisterFactory<CFXAnimatedSingle, IFxAnimatedSingle>("FxAnimatedSingle");
        RegisterFactory<CRampSingle, IRampSingle>("FxRampSingle");
        RegisterFactory<CRampColor, IRampColor>("FxRampColor");
        RegisterFactory<CAnimatedSingleRamp, INestedSingleRamp>("FxAnimatedSingleRamp");
        RegisterFactory<CRampSingleRamp, INestedSingleRamp>("FxRampSingleRamp");
        RegisterFactory<CRampColorRamp, IRampColorRamp>("FxRampColorRamp");
        RegisterFactory<CFXEffectArchetype, IFxEffectArchetype>("FxEffectArchetype");
        RegisterFactory<CFXEffectObject, IFxEffect>("FxEffect");
        RegisterFactory<CFXEffectLibrary, IFxEffectLibrary>("FxEffectLibrary");
        // FxNode's own property set, not a node.
        RegisterFactory<CFXNodeOwnPropertySet, IFxNodePropertySet>("FxNodePropertySet");

        RegisterNodeFactory<CFXNode>(FX_NODE_FACTORY);
        RegisterNodeFactory<CFXSphereEmitter>("FxSphereEmitter");
        RegisterNodeFactory<CFXConeEmitter>("FxConeEmitter");
        RegisterNodeFactory<CFXCubeEmitter>("FxCubeEmitter");
        RegisterNodeFactory<CFXAirField>("FxAirField");
        RegisterNodeFactory<CFXGravityField>("FxGravityField");
        RegisterNodeFactory<CFXCollideField>("FxCollideField");
        RegisterNodeFactory<CFXRadialField>("FxRadialField");
        RegisterNodeFactory<CFXTurbulenceField>("FxTurbulenceField");
        RegisterNodeFactory<CFLDustField>("FLDustField");
        RegisterNodeFactory<CFLBeamField>("FLBeamField");
        RegisterNodeFactory<CFXBasicAppearance>("FxBasicAppearance");
        RegisterNodeFactory<CFXParticleAppearance>("FxParticleAppearance");
        RegisterNodeFactory<CFXRectAppearance>("FxRectAppearance");
        RegisterNodeFactory<CFXPerpAppearance>("FxPerpAppearance");
        RegisterNodeFactory<CFXMeshAppearance>("FxMeshAppearance");
        RegisterNodeFactory<CFXOrientedAppearance>("FxOrientedAppearance");
        RegisterNodeFactory<CFLDustAppearance>("FLDustAppearance");
        RegisterNodeFactory<CFLBeamAppearance>("FLBeamAppearance");
    }

} // namespace AlchemyImpl
