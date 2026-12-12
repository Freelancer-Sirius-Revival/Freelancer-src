// Every DACOM interface id used anywhere in the decomp, in one place.
//
// The strings are the ones the original binaries pass to QueryInterface and CreateInstance; a
// typo is a silent QueryInterface failure at runtime (docs/cross_dll_protocol.md).

#pragma once

#include <cstring>


static const char IID_IAggregateComponent[] = "1.11_IAggregateComponent";
static const char IID_IAlchemy[] = "1.11_IAlchemy";
static const char IID_IAnimatedSingle[] = "1.11_IAnimatedSingle";
static const char IID_IAnimatedSingleRamp[] = "1.11_IAnimatedSingleRamp";
static const char IID_IAnimatedTransform[] = "1.11_IAnimatedTransform";
static const char IID_IAnimation[] = "1.11_IAnimation";
static const char IID_IAnimation2[] = "1.11_IAnimation2";
static const char IID_IBatchedMaterial[] = "1.11_IBatchedMaterial";
static const char IID_IBigImage[] = "1.11_IBigImage";
static const char IID_IBigImage2[] = "1.11_IBigImage2";
static const char IID_ICamera[] = "1.11_ICamera";
static const char IID_ICameraControl[] = "1.11_ICameraControl";
static const char IID_IChannel[] = "1.11_IChannel";
static const char IID_ChannelArchetype[] = "1.11_ChannelArchetype";
static const char IID_ICOManager[] = "1.11_ICOManager";
static const char IID_IComponentFactory[] = "1.11_IComponentFactory";
static const char IID_ICompoundControl[] = "1.11_ICompoundControl";
static const char IID_ICRSpline[] = "1.11_ICRSpline";
static const char IID_ID3DLightControl[] = "1.11_ID3DLightControl";
static const char IID_IDAComponent[] = "1.11_IDAComponent";
static const char IID_IDAConnectionPointContainer[] = "1.11_IDAConnectionPointContainer";
static const char IID_IDataBuffer[] = "1.11_IDataBuffer";
static const char IID_IDeformable[] = "1.11_IDeformable";
static const char IID_IEngine[] = "1.11_IEngine";
static const char IID_IEngine2[] = "1.11_IEngine2";
static const char IID_IEngineComponent[] = "1.11_IEngineComponent";
static const char IID_IFileSystem[] = "1.11_IFileSystem";
static const char IID_IFLAppearance[] = "1.11_IFLAppearance";
static const char IID_IFogControl[] = "1.11_IFogControl";
static const char IID_IFxAppearance[] = "1.11_IFxAppearance";
static const char IID_IFxEffect[] = "1.11_IFxEffect";
static const char IID_IFxEffectArchetype[] = "1.11_IFxEffectArchetype";
static const char IID_IFxEffectLibrary[] = "1.11_IFxEffectLibrary";
static const char IID_IFxEmitter[] = "1.11_IFxEmitter";
static const char IID_IFxField[] = "1.11_IFxField";
static const char IID_IFxMesh[] = "1.11_IFxMesh";
static const char IID_IFxMeshFactory[] = "1.11_IFxMeshFactory";
static const char IID_IFxNode[] = "1.11_IFxNode";
static const char IID_IFxNodeLibrary[] = "1.11_IFxNodeLibrary";
static const char IID_IFxNodePropertySet[] = "1.11_IFxNodePropertySet";
static const char IID_IFxRuntime[] = "1.11_IFxRuntime";
static const char IID_IGammaControl[] = "1.11_IGammaControl";
static const char IID_IGeoTransformControl[] = "1.11_IGeoTransformControl";
static const char IID_IHardpoint[] = "1.11_IHardpoint";
static const char IID_IIKControl[] = "1.11_IIKControl";
static const char IID_ILightControl[] = "1.11_ILightControl";
static const char IID_IMatAnimLibrary[] = "1.11_IMatAnimLibrary";
static const char IID_IMaterial[] = "1.11_IMaterial";
static const char IID_IMaterialBatcher[] = "1.11_IMaterialBatcher";
static const char IID_IMaterialBatcher2[] = "1.11_IMaterialBatcher2";
static const char IID_IMaterialBatcherEvents[] = "1.11_IMaterialBatcherEvents";
static const char IID_IMaterialLibrary[] = "1.11_IMaterialLibrary";
static const char IID_IMatHookUp[] = "1.11_IMatHookUp";
static const char IID_IMesh[] = "1.11_IMesh";
static const char IID_IMotionPath[] = "1.11_IMotionPath";
static const char IID_IParamCurve[] = "1.11_IParamCurve";
static const char IID_IPersistString[] = "1.11_IPersistString";
static const char IID_IProfileParser[] = "1.11_IProfileParser";
static const char IID_IProfileParser2[] = "1.11_IProfileParser2";
static const char IID_IPSysControl[] = "1.11_IPSysControl";
static const char IID_IRampColor[] = "1.11_IRampColor";
static const char IID_IRampColorRamp[] = "1.11_IRampColorRamp";
static const char IID_IRampSingle[] = "1.11_IRampSingle";
static const char IID_IRampSingleRamp[] = "1.11_IRampSingleRamp";
static const char IID_IRenderableMesh[] = "1.11_IRenderableMesh";
static const char IID_IRenderComponent[] = "1.11_IRenderComponent";
static const char IID_IRenderer[] = "1.11_IRenderer";
static const char IID_IRenderer2[] = "1.11_IRenderer2";
static const char IID_IRenderPipeline8B[] = "1.11_IRenderPipeline8B";
static const char IID_IRegExp[] = "1.11_IRegExp";
static const char IID_IReverbControl[] = "1.11_IReverbControl";
static const char IID_IRootData[] = "1.11_IRootData";
static const char IID_IRPDraw[] = "1.11_IRPDraw";
static const char IID_IRPIndexBuffer[] = "1.11_IRPIndexBuffer";
static const char IID_IRPTexture[] = "1.11_IRPTexture";
static const char IID_IRPVertexBuffer[] = "1.11_IRPVertexBuffer";
static const char IID_IScriptControl[] = "1.11_IScriptControl";
static const char IID_IScriptEngine[] = "1.11_IScriptEngine";
static const char IID_ISearchPath[] = "1.11_ISearchPath";
static const char IID_ISoundArchetype[] = "1.11_ISoundArchetype";
static const char IID_ISoundControl[] = "1.11_ISoundControl";
static const char IID_ISoundManager[] = "1.11_ISoundManager";
static const char IID_ISoundManagerStatus[] = "1.11_ISoundManagerStatus";
static const char IID_ISphereMesh[] = "1.11_ISphereMesh";
static const char IID_IStreamer[] = "1.11_IStreamer";
static const char IID_IStreamer2[] = "1.11_IStreamer2";
static const char IID_ISubtitleControl[] = "1.11_ISubtitleControl";
static const char IID_ISystemComponent[] = "1.11_ISystemComponent";
static const char IID_ISystemContainer[] = "1.11_ISystemContainer";
static const char IID_ITextureLibrary2[] = "1.11_ITextureLibrary2";
static const char IID_ITextureLibraryA[] = "1.11_ITextureLibraryA";
static const char IID_ITriMeshAnim[] = "1.11_ITriMeshAnim";
static const char IID_IUserEventControl[] = "1.11_IUserEventControl";
static const char IID_IVertexBufferManager[] = "1.11_IVertexBufferManager";
static const char IID_IVMeshLibrary[] = "1.11_IVMeshLibrary";
static const char IID_IVMeshWire[] = "1.11_IVMeshWire";

namespace Iids
{
    // The exact compare of two interface id strings the QueryInterface and CreateInstance
    // bodies use; the original inlines it in every module. The decomp's
    // Deformable2, EngBase, flmaterials, RendComp, RP9 and Shading test both pointers for null
    // first (false then).
    inline bool Equal(const char* left, const char* right)
    {
        if (left == nullptr || right == nullptr)
            return false;
        return std::strcmp(left, right) == 0;
    }

    // The same compare without the null test, for SoundManager, SoundStreamer and alchemy, whose
    // original QueryInterface bodies compare the requested IID with no null test.
    inline bool EqualNoNullTest(const char* left, const char* right)
    {
        return std::strcmp(left, right) == 0;
    }
}
