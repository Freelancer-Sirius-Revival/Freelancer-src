// The binary interface of Deformable2.dll, dacom.dll and ReadFile.dll as the Deformable2 tests
// use it: the DACOM component manager, the file system, IDeformable and IEngineComponent (which
// the module implements), and the engine, animation, channel, renderer, pipeline, buffer,
// material and camera interfaces (which the test fakes).
//
// These are local copies of the layouts in src/include (Deformable2/IDeformable.h,
// EngBase/EngBase.h, EngBase/IEngineInstance.h, Render/*.h, RendComp/RendComp.h,
// Shading/Shading.h, ReadFile/ReadFile.h, DACOM/DACOM.h) and of two records of
// src/Engine/Deformable2/Deformable2Internal.h. The test does not include those headers, so that
// a rename in src does not break the test build; only the slot order and the record layouts
// matter. abi_check.cpp compares the records with the headers in src.
//
// A method the module implements is pure. A method the test fakes has a default body: the ones
// the module is not expected to call count the call through UnexpectedCall and return 0, so that
// a fake only overrides what it serves.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>

namespace abi
{
    typedef long Genresult;
    typedef long InstanceIndex;
    typedef long ArchetypeIndex;

    static const Genresult GR_OK = 0;
    static const Genresult GR_GENERIC = -1;
    static const Genresult GR_INTERFACE_UNSUPPORTED = -3;
    static const InstanceIndex INVALID_INSTANCE_INDEX = -1;

    // Counts a call of a faked method that the module is not expected to make (defined by the
    // test program).
    int UnexpectedCall(const char* name);

#define ABI_UNEXPECTED(name) { abi::UnexpectedCall(name); return 0; }
#define ABI_UNEXPECTED_VOID(name) { abi::UnexpectedCall(name); }

    struct Vector
    {
        float x, y, z;
    };

    // 3x3, row-major.
    struct Matrix
    {
        float e[3][3];
    };

    struct Transform
    {
        Matrix rotation;
        Vector translation;
    };

    struct Quaternion
    {
        float w, x, y, z;
    };

    // ------------------------------------------------------------------------------------
    // DACOM
    // ------------------------------------------------------------------------------------

    struct IDAComponent
    {
        virtual Genresult __stdcall QueryInterface(const char* iid, void** out) = 0;
        virtual unsigned long __stdcall AddRef() = 0;
        virtual unsigned long __stdcall Release() = 0;
    };

    struct ComponentDesc
    {
        unsigned long Size;
        const char* InterfaceName;
    };

    struct AggregatedComponentDesc : ComponentDesc
    {
        IDAComponent* Outer;
        IDAComponent** InnerOut;
        const char* Value;
    };
    static_assert(sizeof(AggregatedComponentDesc) == 0x14, "AggregatedComponentDesc");

    struct EngineComponentDesc : AggregatedComponentDesc
    {
        IDAComponent* SystemContainer;
    };
    static_assert(sizeof(EngineComponentDesc) == 0x18, "EngineComponentDesc");

    struct NameKey
    {
        const char* Name;
        unsigned long CRC;
    };

    struct ICOManager : IDAComponent
    {
        virtual Genresult __stdcall CreateInstance(ComponentDesc* desc, void** instance) = 0;
        virtual Genresult __stdcall RegisterComponent(IDAComponent* factory, const char* name,
                                                      void* priority) = 0;
        virtual Genresult __stdcall UnregisterComponent(IDAComponent* factory, const char* name) = 0;
        virtual Genresult __stdcall EnumerateComponents(const char* name, void* callback,
                                                        void* context) = 0;
        virtual Genresult __stdcall AddLibrary(const char* dllName) = 0;
        virtual Genresult __stdcall RemoveLibrary(const char* dllName) = 0;
        virtual Genresult __stdcall Shutdown() = 0;
        // Flag 2: iniPath holds the INI text itself.
        virtual Genresult __stdcall SetINIConfig(const char* iniPath, unsigned int flags) = 0;
    };

    struct IComponentFactory : IDAComponent
    {
        virtual Genresult __stdcall CreateInstance(ComponentDesc* desc, void** instance) = 0;
    };

    // The creation descriptor of ReadFile.dll's FileSystem component.
    struct FileSystemDesc : ComponentDesc
    {
        const char* Implementation;
        const char* Path;
        unsigned long Access;
        unsigned long ShareMode;
        void* Security;
        unsigned long Creation;
        unsigned long Flags;
        void* TemplateFile;
        IDAComponent* Parent;
        unsigned long Extra;
        unsigned long FindHandle;
        void* MemBuffer;
        unsigned long MemSize;
        unsigned long MemFlags;
    };
    static_assert(offsetof(FileSystemDesc, FindHandle) == 0x30, "FileSystemDesc prefix");
    static_assert(sizeof(FileSystemDesc) == 0x40, "FileSystemDesc");

    // The file system interface of ReadFile.dll (implemented by the module's file systems).
    struct IFileSystem : IComponentFactory
    {
        virtual int __stdcall CloseFile(unsigned long handle) = 0;
        virtual int __stdcall Read(unsigned long handle, void* buffer, unsigned long size,
                                   unsigned long* bytesRead, unsigned long extra) = 0;
        virtual int __stdcall Write(unsigned long handle, const void* buffer, unsigned long size,
                                    unsigned long* bytesWritten, const void* positionOverride) = 0;
        virtual int __stdcall GetOverlappedResult(unsigned long, unsigned long, unsigned long,
                                                  unsigned long) = 0;
        virtual int __stdcall SeekFile(unsigned long handle, unsigned long offLow,
                                       unsigned long* offHighOut, unsigned long origin) = 0;
        virtual int __stdcall SetEndOfFile(unsigned long handle) = 0;
        virtual unsigned long __stdcall GetSize(unsigned long handle, unsigned long* highOut) = 0;
        virtual int __stdcall LockFileRegion(unsigned long, unsigned long, unsigned long,
                                             unsigned long, unsigned long) = 0;
        virtual int __stdcall UnlockFileRegion(unsigned long, unsigned long, unsigned long,
                                               unsigned long, unsigned long) = 0;
        virtual int __stdcall GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) = 0;
        virtual int __stdcall SetFileTimes(unsigned long, unsigned long, unsigned long,
                                           unsigned long) = 0;
        virtual int __stdcall CreateMapping(unsigned long, unsigned long, unsigned long,
                                            unsigned long, unsigned long, unsigned long) = 0;
        virtual int __stdcall MapFileView(unsigned long, unsigned long, unsigned long,
                                          unsigned long, unsigned long) = 0;
        virtual int __stdcall UnmapFileView(unsigned long) = 0;
        virtual int __stdcall FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) = 0;
        virtual int __stdcall FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) = 0;
        virtual int __stdcall FindClose(unsigned long handle) = 0;
        virtual int __stdcall CreateNode(const char*, unsigned long) = 0;
        virtual int __stdcall RemoveNode(unsigned long) = 0;
        virtual int __stdcall GetCurrentPath(unsigned long, char*) = 0;
        virtual int __stdcall OpenNode(const char* name) = 0;
        virtual int __stdcall RemoveFile(unsigned long) = 0;
        virtual int __stdcall CopyFileTo(unsigned long, unsigned long, unsigned long) = 0;
        virtual int __stdcall MoveFileTo(unsigned long, unsigned long) = 0;
        virtual int __stdcall GetPathAttributes(const char*) = 0;
        virtual int __stdcall SetPathAttributes(unsigned long, unsigned long) = 0;
        virtual int __stdcall GetFileSystemError() = 0;
        virtual int __stdcall OpenByDesc(FileSystemDesc* desc) = 0;
        // The remaining slots are not called by the tests.
    };

    // ------------------------------------------------------------------------------------
    // EngBase
    // ------------------------------------------------------------------------------------

    enum EngineJointType
    {
        JOINT_TYPE_FIX = 0,
        JOINT_TYPE_SPHERE = 4,
        JOINT_TYPE_LOOSE = 6,
    };

    // The joint block GetInstanceRelative answers. Deformable2 reads the limit form of the
    // seven trailing dwords.
    struct EngineJointBlock
    {
        unsigned long Type;
        Vector ParentPos;
        Vector ChildPos;
        Matrix Orient;
        float RollMin;
        float RollMax;
        float Field_0x48;
        float YawMin;
        float YawMax;
        float PitchMin;
        float PitchMax;
    };
    static_assert(sizeof(EngineJointBlock) == 0x17 * 4, "EngineJointBlock");

    // The engine's per-instance callbacks (CBoneRuntime in the module).
    struct IEngineInstance
    {
        virtual void __stdcall InitializeInstance(InstanceIndex inst) = 0;
        virtual void __stdcall CreateInstance(InstanceIndex inst) = 0;
        virtual void __stdcall DestroyInstance(InstanceIndex inst) = 0;
        virtual void __stdcall SetPosition(InstanceIndex inst, Vector const& pos) = 0;
        virtual Vector const& __stdcall GetPosition(InstanceIndex inst) const = 0;
        virtual void __stdcall SetOrientation(InstanceIndex inst, Matrix const& orient) = 0;
        virtual Matrix const& __stdcall GetOrientation(InstanceIndex inst) const = 0;
        virtual void __stdcall SetTransform(InstanceIndex inst, Transform const& xform) = 0;
        virtual Transform const& __stdcall GetTransform(InstanceIndex inst) const = 0;
        virtual void __stdcall GetCenteredRadius(InstanceIndex inst, float* outRadius,
                                                 Vector* outCenter) const = 0;
        virtual void __stdcall SetCenteredRadius(InstanceIndex inst, float radius,
                                                 Vector const& center) = 0;
        virtual void __stdcall SetInstanceFlags(InstanceIndex inst, unsigned long flags) = 0;
        virtual unsigned long __stdcall GetInstanceFlags(InstanceIndex inst) const = 0;
        virtual bool __stdcall JointChanged(InstanceIndex inst) = 0;
    };

    struct IEngine : IDAComponent
    {
        virtual Genresult __stdcall LoadEngineComponents(IDAComponent*) ABI_UNEXPECTED("IEngine::LoadEngineComponents")
        virtual unsigned long __stdcall EnumerateEngineComponents(void*) ABI_UNEXPECTED("IEngine::EnumerateEngineComponents")
        virtual Genresult __stdcall NotifyEngineComponents(void*) ABI_UNEXPECTED("IEngine::NotifyEngineComponents")
        virtual Genresult __stdcall SetSearchPath(const char*) ABI_UNEXPECTED("IEngine::SetSearchPath")
        virtual Genresult __stdcall QuerySearchPath(char*, unsigned long) ABI_UNEXPECTED("IEngine::QuerySearchPath")
        virtual Genresult __stdcall SetFilesystem(IDAComponent*) ABI_UNEXPECTED("IEngine::SetFilesystem")
        virtual Genresult __stdcall GetSearchPath(IDAComponent**) ABI_UNEXPECTED("IEngine::GetSearchPath")
        virtual Genresult __stdcall CreateFileSystem(const char*, IFileSystem**, IComponentFactory*) ABI_UNEXPECTED("IEngine::CreateFileSystem")
        virtual ArchetypeIndex __stdcall CreateCompoundArchetype(NameKey*) ABI_UNEXPECTED("IEngine::CreateCompoundArchetype")
        virtual ArchetypeIndex __stdcall CreateArchetypeHandle(NameKey*, IFileSystem*) ABI_UNEXPECTED("IEngine::CreateArchetypeHandle")
        virtual ArchetypeIndex __stdcall DuplicateArchetype(ArchetypeIndex, NameKey*) ABI_UNEXPECTED("IEngine::DuplicateArchetype")
        virtual unsigned long __stdcall AddRefHandle(ArchetypeIndex) ABI_UNEXPECTED("IEngine::AddRefHandle")
        virtual unsigned long __stdcall ReleaseHandle(ArchetypeIndex) ABI_UNEXPECTED("IEngine::ReleaseHandle")
        virtual NameKey* __stdcall GetArchetypeName(NameKey*, ArchetypeIndex) ABI_UNEXPECTED("IEngine::GetArchetypeName")
        virtual ArchetypeIndex __stdcall FindArchetype(NameKey*) ABI_UNEXPECTED("IEngine::FindArchetype")
        virtual Genresult __stdcall QueryEngineComponent(ArchetypeIndex, const char*, void**) ABI_UNEXPECTED("IEngine::QueryEngineComponent")
        virtual unsigned long __stdcall IsCompoundArchetype(ArchetypeIndex) ABI_UNEXPECTED("IEngine::IsCompoundArchetype")
        virtual Genresult __stdcall EnumerateArchetypeConstraints(ArchetypeIndex, void*, void*) ABI_UNEXPECTED("IEngine::EnumerateArchetypeConstraints")
        virtual Genresult __stdcall EnumerateArchetypeChildren(ArchetypeIndex, void*, void*) ABI_UNEXPECTED("IEngine::EnumerateArchetypeChildren")
        virtual InstanceIndex __stdcall CreateInstanceFromName(NameKey*, IFileSystem*, IEngineInstance*) ABI_UNEXPECTED("IEngine::CreateInstanceFromName")
        virtual InstanceIndex __stdcall CreateInstance(ArchetypeIndex, IEngineInstance*) ABI_UNEXPECTED("IEngine::CreateInstance")
        virtual Genresult __stdcall DestroyInstance(InstanceIndex) ABI_UNEXPECTED("IEngine::DestroyInstance")
        virtual ArchetypeIndex __stdcall GetInstanceArchetype(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceArchetype")
        virtual NameKey* __stdcall GetInstanceName(NameKey*, InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceName")
        virtual Genresult __stdcall UpdateInstance(InstanceIndex, unsigned long, void*) ABI_UNEXPECTED("IEngine::UpdateInstance")
        virtual Genresult __stdcall SetInstanceTransform(InstanceIndex, IEngineInstance*) ABI_UNEXPECTED("IEngine::SetInstanceTransform")
        virtual Genresult __stdcall GetInstanceTransformObject(InstanceIndex, IEngineInstance**) ABI_UNEXPECTED("IEngine::GetInstanceTransformObject")
        virtual Genresult __stdcall QueryInstance(InstanceIndex, const char*, void**) ABI_UNEXPECTED("IEngine::QueryInstance")
        virtual Genresult __stdcall SetInstanceUserData(InstanceIndex, void*) ABI_UNEXPECTED("IEngine::SetInstanceUserData")
        virtual void* __stdcall GetInstanceUserData(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceUserData")
        virtual Genresult __stdcall SetInstanceExtent(InstanceIndex, unsigned long, float, const Vector*) ABI_UNEXPECTED("IEngine::SetInstanceExtent")
        virtual Genresult __stdcall GetInstanceExtent(InstanceIndex, unsigned long, float*, Vector*) ABI_UNEXPECTED("IEngine::GetInstanceExtent")
        virtual void __stdcall SetInstancePosition(InstanceIndex, const Vector*) ABI_UNEXPECTED_VOID("IEngine::SetInstancePosition")
        virtual const Vector* __stdcall GetInstancePosition(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstancePosition")
        virtual void __stdcall SetInstanceOrientation(InstanceIndex, const Matrix*) ABI_UNEXPECTED_VOID("IEngine::SetInstanceOrientation")
        virtual const Matrix* __stdcall GetInstanceOrientation(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceOrientation")
        virtual void __stdcall SetInstanceMatrix(InstanceIndex, const Transform*) ABI_UNEXPECTED_VOID("IEngine::SetInstanceMatrix")
        virtual const Transform* __stdcall GetInstanceTransform(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceTransform")
        virtual Genresult __stdcall NoOp41(void*, void*) ABI_UNEXPECTED("IEngine::NoOp41")
        virtual float* __stdcall GetIdentityMatrix(void*) ABI_UNEXPECTED("IEngine::GetIdentityMatrix")
        virtual Genresult __stdcall NoOp43(void*, void*) ABI_UNEXPECTED("IEngine::NoOp43")
        virtual float* __stdcall GetIdentityMatrix2(void*) ABI_UNEXPECTED("IEngine::GetIdentityMatrix2")
        virtual void __stdcall SetTransformUser(InstanceIndex, unsigned long) ABI_UNEXPECTED_VOID("IEngine::SetTransformUser")
        virtual unsigned long __stdcall GetTransformUser(InstanceIndex) ABI_UNEXPECTED("IEngine::GetTransformUser")
        virtual unsigned long __stdcall CreateJoint(InstanceIndex, InstanceIndex, const unsigned long*) ABI_UNEXPECTED("IEngine::CreateJoint")
        virtual unsigned long __stdcall DestroyJoint(InstanceIndex, InstanceIndex) ABI_UNEXPECTED("IEngine::DestroyJoint")
        virtual EngineJointBlock* __stdcall GetInstanceRelative(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceRelative")
        virtual unsigned long __stdcall SetJointParams(InstanceIndex, unsigned long, const float*) ABI_UNEXPECTED("IEngine::SetJointParams")
        virtual unsigned long __stdcall GetJointParams(InstanceIndex, unsigned long, float*) ABI_UNEXPECTED("IEngine::GetJointParams")
        virtual InstanceIndex __stdcall FindMappedInstance(InstanceIndex) ABI_UNEXPECTED("IEngine::FindMappedInstance")
        virtual InstanceIndex __stdcall GetInstanceParent(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceParent")
        virtual InstanceIndex __stdcall GetRelatedInstance(InstanceIndex, unsigned long, InstanceIndex) ABI_UNEXPECTED("IEngine::GetRelatedInstance")
        virtual InstanceIndex __stdcall GetInstanceRoot(InstanceIndex) ABI_UNEXPECTED("IEngine::GetInstanceRoot")
        virtual void* __stdcall FindArchetypeChild(ArchetypeIndex, ArchetypeIndex) ABI_UNEXPECTED("IEngine::FindArchetypeChild")
        virtual unsigned long __stdcall RejectOperation(void*, void*) ABI_UNEXPECTED("IEngine::RejectOperation")
    };

    // Implemented by the module (CDeformable).
    struct IEngineComponent : IDAComponent
    {
        virtual int __stdcall Initialize() = 0;
        virtual int __stdcall CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) = 0;
        virtual int __stdcall DuplicateArchetype(ArchetypeIndex newArchetype,
                                                 ArchetypeIndex oldArchetype) = 0;
        virtual int __stdcall DestroyArchetype(ArchetypeIndex archetype) = 0;
        virtual int __stdcall QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) = 0;
        virtual int __stdcall CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) = 0;
        virtual int __stdcall DestroyInstance(InstanceIndex instance) = 0;
        virtual int __stdcall UpdateInstance(InstanceIndex instance, void* deltaBits) = 0;
        virtual int __stdcall QueryInstance(InstanceIndex instance, const char* iid, void** out) = 0;
        virtual int __stdcall Notify(void* deltaBits) = 0;
    };

    struct IAnimation2 : IDAComponent
    {
        virtual void* __stdcall OpenScript(IFileSystem*) ABI_UNEXPECTED("IAnimation2::OpenScript")
        virtual Genresult __stdcall CloseScript(void*) ABI_UNEXPECTED("IAnimation2::CloseScript")
        virtual float __stdcall GetScriptDuration(unsigned long) ABI_UNEXPECTED("IAnimation2::GetScriptDuration")
        virtual float __stdcall GetNamedDuration(void*, const char*) ABI_UNEXPECTED("IAnimation2::GetNamedDuration")
        virtual Genresult __stdcall EnumScriptNames(void*, void*, void*) ABI_UNEXPECTED("IAnimation2::EnumScriptNames")
        virtual Genresult __stdcall FindScriptName(void*, void*, const char*, void*) ABI_UNEXPECTED("IAnimation2::FindScriptName")
        virtual unsigned long __stdcall PlayScript(void*, InstanceIndex, const char*, void*, void*) ABI_UNEXPECTED("IAnimation2::PlayScript")
        virtual Genresult __stdcall DestroyScript(unsigned long) ABI_UNEXPECTED("IAnimation2::DestroyScript")
        virtual unsigned long __stdcall EvalPlayback(unsigned long, unsigned long, float, float, void*, void*, void*, const Transform*) ABI_UNEXPECTED("IAnimation2::EvalPlayback")
        virtual unsigned long __stdcall EvalStored(unsigned long) ABI_UNEXPECTED("IAnimation2::EvalStored")
        virtual unsigned long __stdcall ApplyChannels(unsigned long) ABI_UNEXPECTED("IAnimation2::ApplyChannels")
        virtual unsigned long __stdcall StopPlayback(unsigned long) ABI_UNEXPECTED("IAnimation2::StopPlayback")
        virtual unsigned long __stdcall StopChannels(unsigned long, void*) ABI_UNEXPECTED("IAnimation2::StopChannels")
        virtual float __stdcall GetStoredDuration(unsigned long) ABI_UNEXPECTED("IAnimation2::GetStoredDuration")
        virtual unsigned long __stdcall FilterObjects(unsigned long) ABI_UNEXPECTED("IAnimation2::FilterObjects")
        virtual unsigned long __stdcall SetOverlayPos(unsigned long, const Vector*) ABI_UNEXPECTED("IAnimation2::SetOverlayPos")
        virtual unsigned long __stdcall SetOverlayExtra(unsigned long, const Matrix*) ABI_UNEXPECTED("IAnimation2::SetOverlayExtra")
        virtual unsigned long __stdcall HasObject(unsigned long, void*) ABI_UNEXPECTED("IAnimation2::HasObject")
        virtual unsigned long __stdcall TouchMapped(unsigned long, Vector*, Vector*) ABI_UNEXPECTED("IAnimation2::TouchMapped")
        virtual unsigned long __stdcall AddOverlayPos(unsigned long, const Vector*) ABI_UNEXPECTED("IAnimation2::AddOverlayPos")
        virtual unsigned long __stdcall GetFirstInstanceField(unsigned long, unsigned long*) ABI_UNEXPECTED("IAnimation2::GetFirstInstanceField")
        virtual unsigned long __stdcall GetPlaybackRootHeight(unsigned long, float*) ABI_UNEXPECTED("IAnimation2::GetPlaybackRootHeight")
        virtual unsigned long __stdcall GetNamedRootHeight(void*, const char*, float*) ABI_UNEXPECTED("IAnimation2::GetNamedRootHeight")
        virtual unsigned long __stdcall FindObject(unsigned long, const void*) ABI_UNEXPECTED("IAnimation2::FindObject")
        virtual void __stdcall MixerWalk(unsigned long, float) ABI_UNEXPECTED_VOID("IAnimation2::MixerWalk")
        virtual unsigned long __stdcall MixerWalkAll(float) ABI_UNEXPECTED("IAnimation2::MixerWalkAll")
        virtual void* __stdcall CreateEmptyScript() ABI_UNEXPECTED("IAnimation2::CreateEmptyScript")
        virtual unsigned long __stdcall AddScriptNames(void*, IFileSystem*, const char**, int) ABI_UNEXPECTED("IAnimation2::AddScriptNames")
        virtual unsigned long __stdcall RemoveScriptNames(void*, const char**, int) ABI_UNEXPECTED("IAnimation2::RemoveScriptNames")
        virtual unsigned long __stdcall EnumFsScripts(void*, IFileSystem*, void*) ABI_UNEXPECTED("IAnimation2::EnumFsScripts")
        virtual unsigned long __stdcall HasScriptName(void*, const char*) ABI_UNEXPECTED("IAnimation2::HasScriptName")
        virtual unsigned long __stdcall GetScriptNameCount(void*, unsigned long*) ABI_UNEXPECTED("IAnimation2::GetScriptNameCount")
        virtual unsigned long __stdcall EnumObjects(void*, unsigned long, void*) ABI_UNEXPECTED("IAnimation2::EnumObjects")
        virtual unsigned long __stdcall RegisterHandle(unsigned long) ABI_UNEXPECTED("IAnimation2::RegisterHandle")
        virtual unsigned long __stdcall HasHandle(unsigned long, unsigned char*) ABI_UNEXPECTED("IAnimation2::HasHandle")
        virtual unsigned long __stdcall UnregisterHandle(unsigned long) ABI_UNEXPECTED("IAnimation2::UnregisterHandle")
    };

    static const unsigned long TYPED_TYPE_QUAT = 4;
    static const unsigned long BIND_KIND_JOINT = 0;

    struct ChannelBinding
    {
        unsigned long Kind;
        void* Sink;
        void* SinkContext;
        InstanceIndex Instance;
    };

    struct ChannelPlayHeader
    {
        float StartTime;
        unsigned long LoopFlags;
        float Rate;
        float BlendDuration;
        float Scale;
        float TranslationScale;
        const Transform* PlayTransform;
    };

    // The owner callback of a typed channel (CIkEvent in the module): a C++ member call.
    struct IChannelOwner
    {
        virtual int Apply(float* sampled, unsigned long channelKey, const ChannelBinding* binding,
                          float time) = 0;
    };

    struct IChannel : IDAComponent
    {
        virtual unsigned long __stdcall CreateTyped(void*, unsigned long, const ChannelBinding*, long) ABI_UNEXPECTED("IChannel::CreateTyped")
        virtual unsigned long __stdcall CreateFromObject(void*, const ChannelBinding*, long) ABI_UNEXPECTED("IChannel::CreateFromObject")
        virtual unsigned long __stdcall Destroy(unsigned long) ABI_UNEXPECTED("IChannel::Destroy")
        virtual unsigned long __stdcall GetObject(unsigned long, void**) ABI_UNEXPECTED("IChannel::GetObject")
        virtual unsigned char __stdcall Play(unsigned long, const ChannelPlayHeader*) ABI_UNEXPECTED("IChannel::Play")
        virtual unsigned char __stdcall StopGraph(unsigned long) ABI_UNEXPECTED("IChannel::StopGraph")
        virtual float __stdcall GetTime(unsigned long) ABI_UNEXPECTED("IChannel::GetTime")
        virtual unsigned char __stdcall SetTime(unsigned long, float) ABI_UNEXPECTED("IChannel::SetTime")
        virtual Genresult __stdcall SetUser(unsigned long, unsigned long) ABI_UNEXPECTED("IChannel::SetUser")
        virtual float __stdcall GetUser(unsigned long) ABI_UNEXPECTED("IChannel::GetUser")
        virtual Genresult __stdcall SetOverlayPos(unsigned long, const Vector*) ABI_UNEXPECTED("IChannel::SetOverlayPos")
        virtual Genresult __stdcall SetOverlayExtra(unsigned long, const Matrix*) ABI_UNEXPECTED("IChannel::SetOverlayExtra")
        virtual unsigned char __stdcall InMixer(unsigned long) ABI_UNEXPECTED("IChannel::InMixer")
        virtual ChannelBinding* __stdcall GetBinding(ChannelBinding*, unsigned long) ABI_UNEXPECTED("IChannel::GetBinding")
        virtual Genresult __stdcall AddOverlayPos(unsigned long, const Vector*) ABI_UNEXPECTED("IChannel::AddOverlayPos")
        virtual Genresult __stdcall GetMapped(unsigned long, unsigned char*) ABI_UNEXPECTED("IChannel::GetMapped")
    };

    // ------------------------------------------------------------------------------------
    // Render
    // ------------------------------------------------------------------------------------

    struct IRenderPipeline : IDAComponent
    {
        virtual Genresult __stdcall Startup(const char*) ABI_UNEXPECTED("IRenderPipeline::Startup")
        virtual Genresult __stdcall ShutdownPipeline() ABI_UNEXPECTED("IRenderPipeline::ShutdownPipeline")
        virtual Genresult __stdcall SetPipelineState(int, int) ABI_UNEXPECTED("IRenderPipeline::SetPipelineState")
        virtual Genresult __stdcall GetPipelineState(int, int*) ABI_UNEXPECTED("IRenderPipeline::GetPipelineState")
        virtual Genresult __stdcall GetDeviceInfo(void*) ABI_UNEXPECTED("IRenderPipeline::GetDeviceInfo")
        virtual Genresult __stdcall QueryDeviceAbility(unsigned int, unsigned long*) ABI_UNEXPECTED("IRenderPipeline::QueryDeviceAbility")
        virtual Genresult __stdcall GetDisplayModeCount(unsigned int*) ABI_UNEXPECTED("IRenderPipeline::GetDisplayModeCount")
        virtual Genresult __stdcall GetDisplayModeEnum(unsigned int, void*) ABI_UNEXPECTED("IRenderPipeline::GetDisplayModeEnum")
        virtual Genresult __stdcall SelectMode(const void*, unsigned int*) ABI_UNEXPECTED("IRenderPipeline::SelectMode")
        virtual Genresult __stdcall CreateBuffers(HWND, const void*, void*) ABI_UNEXPECTED("IRenderPipeline::CreateBuffers")
        virtual Genresult __stdcall GetModeBlob(unsigned long*, void*) ABI_UNEXPECTED("IRenderPipeline::GetModeBlob")
        virtual Genresult __stdcall DestroyGPUResources() ABI_UNEXPECTED("IRenderPipeline::DestroyGPUResources")
        virtual Genresult __stdcall ClearBuffers(unsigned long, const void*) ABI_UNEXPECTED("IRenderPipeline::ClearBuffers")
        virtual Genresult __stdcall SwapBuffers() ABI_UNEXPECTED("IRenderPipeline::SwapBuffers")
        virtual Genresult __stdcall LockBuffer(void*) ABI_UNEXPECTED("IRenderPipeline::LockBuffer")
        virtual Genresult __stdcall UnlockBuffer() ABI_UNEXPECTED("IRenderPipeline::UnlockBuffer")
        virtual Genresult __stdcall GetBufferInterface(void*, void*) ABI_UNEXPECTED("IRenderPipeline::GetBufferInterface")
        virtual Genresult __stdcall GetDeviceStats(void*) ABI_UNEXPECTED("IRenderPipeline::GetDeviceStats")
        virtual Genresult __stdcall SetViewportRect(int, int, int, int) ABI_UNEXPECTED("IRenderPipeline::SetViewportRect")
        virtual Genresult __stdcall GetViewportRect(int*, int*, int*, int*) ABI_UNEXPECTED("IRenderPipeline::GetViewportRect")
        virtual Genresult __stdcall SetDepthRange(float, float) ABI_UNEXPECTED("IRenderPipeline::SetDepthRange")
        virtual Genresult __stdcall GetDepthRange(float*, float*) ABI_UNEXPECTED("IRenderPipeline::GetDepthRange")
        virtual Genresult __stdcall SetWindow(HWND, int, int, int, int) ABI_UNEXPECTED("IRenderPipeline::SetWindow")
        virtual Genresult __stdcall GetWindow(HWND*, int*, int*, int*, int*) ABI_UNEXPECTED("IRenderPipeline::GetWindow")
        virtual Genresult __stdcall SetWorld(const Transform*) ABI_UNEXPECTED("IRenderPipeline::SetWorld")
        virtual Genresult __stdcall GetWorld(Transform*) ABI_UNEXPECTED("IRenderPipeline::GetWorld")
        virtual Genresult __stdcall SetView(const Transform*) ABI_UNEXPECTED("IRenderPipeline::SetView")
        virtual Genresult __stdcall GetView(Transform*) ABI_UNEXPECTED("IRenderPipeline::GetView")
        virtual Genresult __stdcall SetModelview(const Transform*) ABI_UNEXPECTED("IRenderPipeline::SetModelview")
        virtual Genresult __stdcall GetModelview(Transform*) ABI_UNEXPECTED("IRenderPipeline::GetModelview")
        virtual Genresult __stdcall SetProjection(const float*) ABI_UNEXPECTED("IRenderPipeline::SetProjection")
        virtual Genresult __stdcall GetProjection(float*) ABI_UNEXPECTED("IRenderPipeline::GetProjection")
        virtual Genresult __stdcall SetLookat(float, float, float, float, float, float, float, float, float) ABI_UNEXPECTED("IRenderPipeline::SetLookat")
        virtual Genresult __stdcall SetOrtho(float, float, float, float, float, float) ABI_UNEXPECTED("IRenderPipeline::SetOrtho")
        virtual Genresult __stdcall SetPerspective(float, float, float, float) ABI_UNEXPECTED("IRenderPipeline::SetPerspective")
        virtual Genresult __stdcall SetLight(void*, const void*) ABI_UNEXPECTED("IRenderPipeline::SetLight")
        virtual Genresult __stdcall DestroyLight(void*) ABI_UNEXPECTED("IRenderPipeline::DestroyLight")
        virtual Genresult __stdcall GetLight(void*, void*) ABI_UNEXPECTED("IRenderPipeline::GetLight")
        virtual Genresult __stdcall SetLightEnable(void*, int) ABI_UNEXPECTED("IRenderPipeline::SetLightEnable")
        virtual Genresult __stdcall GetLightEnable(void*, int*) ABI_UNEXPECTED("IRenderPipeline::GetLightEnable")
        virtual Genresult __stdcall SetMaterial(const void*) ABI_UNEXPECTED("IRenderPipeline::SetMaterial")
        virtual Genresult __stdcall GetMaterial(void*) ABI_UNEXPECTED("IRenderPipeline::GetMaterial")
        virtual Genresult __stdcall CreateTexture(int, int, unsigned int*, unsigned int, unsigned int, void**) ABI_UNEXPECTED("IRenderPipeline::CreateTexture")
        virtual Genresult __stdcall DestroyTexture(void*) ABI_UNEXPECTED("IRenderPipeline::DestroyTexture")
        virtual Genresult __stdcall IsTexture(void*) ABI_UNEXPECTED("IRenderPipeline::IsTexture")
        virtual Genresult __stdcall LockTexture(void*, int, unsigned long*) ABI_UNEXPECTED("IRenderPipeline::LockTexture")
        virtual Genresult __stdcall UnlockTexture(void*, int) ABI_UNEXPECTED("IRenderPipeline::UnlockTexture")
        virtual Genresult __stdcall GetTextureFormat(void*, int*) ABI_UNEXPECTED("IRenderPipeline::GetTextureFormat")
        virtual Genresult __stdcall GetTextureDim(void*, unsigned int*, unsigned int*, int*) ABI_UNEXPECTED("IRenderPipeline::GetTextureDim")
        virtual Genresult __stdcall GetTextureInterface(void*, void*, void*) ABI_UNEXPECTED("IRenderPipeline::GetTextureInterface")
        virtual Genresult __stdcall SetTextureLevelData(void*, int, int, int, unsigned int, unsigned int*, const void*, void*, void*) ABI_UNEXPECTED("IRenderPipeline::SetTextureLevelData")
        virtual Genresult __stdcall BlitTexture(void*, int, void*, int) ABI_UNEXPECTED("IRenderPipeline::BlitTexture")
        virtual Genresult __stdcall SetRenderTarget(void*, void*, void*) ABI_UNEXPECTED("IRenderPipeline::SetRenderTarget")
        virtual Genresult __stdcall GetRenderTarget(void*) ABI_UNEXPECTED("IRenderPipeline::GetRenderTarget")
        virtual Genresult __stdcall BeginScene() ABI_UNEXPECTED("IRenderPipeline::BeginScene")
        virtual Genresult __stdcall EndScene() ABI_UNEXPECTED("IRenderPipeline::EndScene")
        virtual Genresult __stdcall ResetRenderStatesToDefaults() ABI_UNEXPECTED("IRenderPipeline::ResetRenderStatesToDefaults")
        virtual Genresult __stdcall SetRenderState(int, int) ABI_UNEXPECTED("IRenderPipeline::SetRenderState")
        virtual Genresult __stdcall GetRenderState(int, int*) ABI_UNEXPECTED("IRenderPipeline::GetRenderState")
        virtual Genresult __stdcall SetTextureStageState(int, int, int) ABI_UNEXPECTED("IRenderPipeline::SetTextureStageState")
        virtual Genresult __stdcall GetTextureStageState(int, int, int*) ABI_UNEXPECTED("IRenderPipeline::GetTextureStageState")
        virtual Genresult __stdcall SetTextureStageTransform(int, const float*) ABI_UNEXPECTED("IRenderPipeline::SetTextureStageTransform")
        virtual Genresult __stdcall GetTextureStageTransform(int, float*) ABI_UNEXPECTED("IRenderPipeline::GetTextureStageTransform")
        virtual Genresult __stdcall SetTextureStageTexture(int, void*) ABI_UNEXPECTED("IRenderPipeline::SetTextureStageTexture")
        virtual Genresult __stdcall GetTextureStageTexture(int, void**) ABI_UNEXPECTED("IRenderPipeline::GetTextureStageTexture")
        virtual Genresult __stdcall VerifyState() ABI_UNEXPECTED("IRenderPipeline::VerifyState")
        virtual Genresult __stdcall DrawPrimitive(unsigned long, unsigned int, const void*, unsigned int, void*) ABI_UNEXPECTED("IRenderPipeline::DrawPrimitive")
        virtual Genresult __stdcall DrawIndexedPrimitiveUp(unsigned long, unsigned int, const void*, unsigned int, const void*, unsigned int, unsigned long) ABI_UNEXPECTED("IRenderPipeline::DrawIndexedPrimitiveUp")
        virtual Genresult __stdcall DrawPrimitiveVB(unsigned long, void*, unsigned int, unsigned int, void*) ABI_UNEXPECTED("IRenderPipeline::DrawPrimitiveVB")
        virtual Genresult __stdcall DrawIndexedPrimitiveVB(unsigned long, void*, unsigned int, unsigned int, const void*, unsigned int, unsigned long) ABI_UNEXPECTED("IRenderPipeline::DrawIndexedPrimitiveVB")
        virtual Genresult __stdcall AddLight(void*) ABI_UNEXPECTED("IRenderPipeline::AddLight")
        virtual Genresult __stdcall RemoveLight(void*) ABI_UNEXPECTED("IRenderPipeline::RemoveLight")
        virtual Genresult __stdcall UpdateLight(void*) ABI_UNEXPECTED("IRenderPipeline::UpdateLight")
        virtual Genresult __stdcall SetWorldN(int, const Transform*) ABI_UNEXPECTED("IRenderPipeline::SetWorldN")
    };

    struct RpVertexStream
    {
        const unsigned char* Base;
        unsigned int ByteSize;
        unsigned int Stride;
        const unsigned long* IndexArray;
        unsigned int Count;
    };

    struct RpVertexSrcDesc
    {
        unsigned int Flags;
        RpVertexStream Position;
        RpVertexStream Normal;
        RpVertexStream Diffuse;
        RpVertexStream Tex[2];
        unsigned int SrcFvf;
        unsigned int SrcCount;
    };
    static_assert(sizeof(RpVertexSrcDesc) == 0x70, "RpVertexSrcDesc");

    struct VBListing
    {
        void* VertexBuffer;
        unsigned long Fvf;
        unsigned long BaseVertex;
    };

    struct IBScratch
    {
        void* IndexBuffer;
        unsigned long Bias;
    };

    struct IRPIndexBuffer : IDAComponent
    {
        virtual Genresult __stdcall CreateIB(unsigned int, unsigned int**, unsigned int) ABI_UNEXPECTED("IRPIndexBuffer::CreateIB")
        virtual Genresult __stdcall DestroyIB(void**) ABI_UNEXPECTED("IRPIndexBuffer::DestroyIB")
        virtual Genresult __stdcall ResizeIB(void*, unsigned int) ABI_UNEXPECTED("IRPIndexBuffer::ResizeIB")
        virtual Genresult __stdcall CopyIndices(void*, unsigned int*, const unsigned short*, unsigned int) ABI_UNEXPECTED("IRPIndexBuffer::CopyIndices")
        virtual Genresult __stdcall LockIB(void*, unsigned int*, void**, unsigned int) ABI_UNEXPECTED("IRPIndexBuffer::LockIB")
        virtual Genresult __stdcall UnlockIB(void*) ABI_UNEXPECTED("IRPIndexBuffer::UnlockIB")
        virtual Genresult __stdcall SelectIB(void*, unsigned int, unsigned int, unsigned int) ABI_UNEXPECTED("IRPIndexBuffer::SelectIB")
        virtual Genresult __stdcall GetIBCapacity(void*, unsigned int*) ABI_UNEXPECTED("IRPIndexBuffer::GetIBCapacity")
        virtual Genresult __stdcall IsIBValid(void*) ABI_UNEXPECTED("IRPIndexBuffer::IsIBValid")
    };

    struct IRPVertexBuffer : IDAComponent
    {
        virtual Genresult __stdcall CreateVB(unsigned int, unsigned int, unsigned int**, unsigned int) ABI_UNEXPECTED("IRPVertexBuffer::CreateVB")
        virtual Genresult __stdcall DestroyVB(void**) ABI_UNEXPECTED("IRPVertexBuffer::DestroyVB")
        virtual Genresult __stdcall ResizeVB(void*, unsigned int, unsigned int) ABI_UNEXPECTED("IRPVertexBuffer::ResizeVB")
        virtual Genresult __stdcall CopyVertices(void*, unsigned int*, const RpVertexSrcDesc*, unsigned int, unsigned int) ABI_UNEXPECTED("IRPVertexBuffer::CopyVertices")
        virtual Genresult __stdcall LockVB(void*, unsigned int*, void**, unsigned int) ABI_UNEXPECTED("IRPVertexBuffer::LockVB")
        virtual Genresult __stdcall UnlockVB(void*) ABI_UNEXPECTED("IRPVertexBuffer::UnlockVB")
        virtual Genresult __stdcall UnsupportedVertexBufferOperation(void*) ABI_UNEXPECTED("IRPVertexBuffer::UnsupportedVertexBufferOperation")
        virtual Genresult __stdcall SelectVB(void*) ABI_UNEXPECTED("IRPVertexBuffer::SelectVB")
        virtual Genresult __stdcall GetVBInfo(void*, unsigned int*, unsigned int*) ABI_UNEXPECTED("IRPVertexBuffer::GetVBInfo")
        virtual Genresult __stdcall IsVBValid(void*) ABI_UNEXPECTED("IRPVertexBuffer::IsVBValid")
    };

    struct IMaterial;

    struct MaterialSubmitContext
    {
        InstanceIndex Inst;
        const Transform* World;
        const Transform* View;
        const RpVertexSrcDesc* SourceVertices;
        unsigned short* Indices;
        VBListing* VertexListing;
        IBScratch* IndexScratch;
        IMaterial* ReplacedMaterial;
        void* MaterialContext;
    };

    struct IMaterial : IDAComponent
    {
        virtual Genresult __stdcall Initialize(IDAComponent*) ABI_UNEXPECTED("IMaterial::Initialize")
        virtual Genresult __stdcall LoadFromFileSystem(IFileSystem*) ABI_UNEXPECTED("IMaterial::LoadFromFileSystem")
        virtual Genresult __stdcall SaveProperties(IFileSystem*) ABI_UNEXPECTED("IMaterial::SaveProperties")
        virtual Genresult __stdcall ApplyVerify(void*, float) ABI_UNEXPECTED("IMaterial::ApplyVerify")
        virtual Genresult __stdcall ResolveTextures(float) ABI_UNEXPECTED("IMaterial::ResolveTextures")
        virtual Genresult __stdcall Bind(MaterialSubmitContext*) ABI_UNEXPECTED("IMaterial::Bind")
        virtual Genresult __stdcall Teardown(MaterialSubmitContext*) ABI_UNEXPECTED("IMaterial::Teardown")
        virtual Genresult __stdcall Submit(MaterialSubmitContext*, unsigned long, unsigned long, unsigned long, unsigned long, unsigned long, unsigned long) ABI_UNEXPECTED("IMaterial::Submit")
        virtual Genresult __stdcall SetName(const char*) ABI_UNEXPECTED("IMaterial::SetName")
        virtual Genresult __stdcall GetName(char*, unsigned long) ABI_UNEXPECTED("IMaterial::GetName")
        virtual Genresult __stdcall CopyClassName(char*, unsigned long) ABI_UNEXPECTED("IMaterial::CopyClassName")
        virtual Genresult __stdcall GetPassCount(int*) ABI_UNEXPECTED("IMaterial::GetPassCount")
        virtual Genresult __stdcall GetRenderFlags(unsigned long*) ABI_UNEXPECTED("IMaterial::GetRenderFlags")
        virtual Genresult __stdcall GetParameterCount(unsigned long*) ABI_UNEXPECTED("IMaterial::GetParameterCount")
        virtual Genresult __stdcall GetParameterDescriptor(unsigned long, void*) ABI_UNEXPECTED("IMaterial::GetParameterDescriptor")
        virtual Genresult __stdcall GetParameterValue(unsigned long, void*) ABI_UNEXPECTED("IMaterial::GetParameterValue")
        virtual Genresult __stdcall SetParameterValue(unsigned long, void*) ABI_UNEXPECTED("IMaterial::SetParameterValue")
        virtual const char* __thiscall ClassName() ABI_UNEXPECTED("IMaterial::ClassName")
        virtual ~IMaterial() {}
        virtual Genresult __thiscall InitializeFromDescriptor(void*) ABI_UNEXPECTED("IMaterial::InitializeFromDescriptor")
        virtual Genresult __thiscall ApplyInitialRenderStates(void*) ABI_UNEXPECTED("IMaterial::ApplyInitialRenderStates")
        virtual Genresult __thiscall Setup() ABI_UNEXPECTED("IMaterial::Setup")
        virtual bool __thiscall ValueWithinDeclaredRange(unsigned long, void*, void*) ABI_UNEXPECTED("IMaterial::ValueWithinDeclaredRange")
        virtual Genresult __thiscall StoreParameterValue(unsigned long, void*, void*) ABI_UNEXPECTED("IMaterial::StoreParameterValue")
        virtual unsigned long __thiscall GetParameterTable(void**) ABI_UNEXPECTED("IMaterial::GetParameterTable")
        virtual void* __thiscall GetParameterAddress(unsigned long) ABI_UNEXPECTED("IMaterial::GetParameterAddress")
        virtual Genresult __stdcall InnerQueryInterface(const char*, void**) ABI_UNEXPECTED("IMaterial::InnerQueryInterface")
        virtual unsigned long __stdcall InnerAddRef() ABI_UNEXPECTED("IMaterial::InnerAddRef")
        virtual unsigned long __stdcall InnerRelease() ABI_UNEXPECTED("IMaterial::InnerRelease")
    };

    static const int MAP_RULE_NAME = 0;

    struct IMaterialLibrary : IDAComponent
    {
        virtual Genresult __stdcall AddMapRule(int, const char*, const char*) ABI_UNEXPECTED("IMaterialLibrary::AddMapRule")
        virtual Genresult __stdcall FindMapRule(int, const char*, void*, char*) ABI_UNEXPECTED("IMaterialLibrary::FindMapRule")
        virtual Genresult __stdcall RemapType(const char*, const char*, void*, char*) ABI_UNEXPECTED("IMaterialLibrary::RemapType")
        virtual Genresult __stdcall RemoveMapRule(int, const char*) ABI_UNEXPECTED("IMaterialLibrary::RemoveMapRule")
        virtual Genresult __stdcall AllocateGroup(unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::AllocateGroup")
        virtual Genresult __stdcall LoadFromFileSystem(IFileSystem*, void*) ABI_UNEXPECTED("IMaterialLibrary::LoadFromFileSystem")
        virtual Genresult __stdcall UnsupportedOperation(void*, void*) ABI_UNEXPECTED("IMaterialLibrary::UnsupportedOperation")
        virtual Genresult __stdcall DeleteGroup(int) ABI_UNEXPECTED("IMaterialLibrary::DeleteGroup")
        virtual Genresult __stdcall ApplyVerifyGroup(int, void*, float) ABI_UNEXPECTED("IMaterialLibrary::ApplyVerifyGroup")
        virtual Genresult __stdcall ResolveTexturesGroup(int, float) ABI_UNEXPECTED("IMaterialLibrary::ResolveTexturesGroup")
        virtual Genresult __stdcall SetGroupName(int, const char*) ABI_UNEXPECTED("IMaterialLibrary::SetGroupName")
        virtual Genresult __stdcall GetGroupName(int, char*, unsigned long) ABI_UNEXPECTED("IMaterialLibrary::GetGroupName")
        virtual Genresult __stdcall FindOrCreate(const char*, const char*, IDAComponent*, IMaterial**) ABI_UNEXPECTED("IMaterialLibrary::FindOrCreate")
        virtual Genresult __stdcall FindMaterialByCRC(const NameKey*, IMaterial**) ABI_UNEXPECTED("IMaterialLibrary::FindMaterialByCRC")
        virtual Genresult __stdcall AddMaterial(int, const NameKey*, IMaterial*) ABI_UNEXPECTED("IMaterialLibrary::AddMaterial")
        virtual Genresult __stdcall RemoveMaterial(unsigned long, const NameKey*) ABI_UNEXPECTED("IMaterialLibrary::RemoveMaterial")
        virtual Genresult __stdcall GetGroupCount(unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::GetGroupCount")
        virtual Genresult __stdcall EnumGroup(unsigned long, unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::EnumGroup")
        virtual Genresult __stdcall GetGroupMaterialCount(unsigned long, int*) ABI_UNEXPECTED("IMaterialLibrary::GetGroupMaterialCount")
        virtual Genresult __stdcall EnumGroupMaterial(unsigned long, unsigned long, IMaterial**) ABI_UNEXPECTED("IMaterialLibrary::EnumGroupMaterial")
        virtual Genresult __stdcall SetGlobalRecord(unsigned long, const unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::SetGlobalRecord")
        virtual Genresult __stdcall SetGlobalRecordValue(unsigned long, const unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::SetGlobalRecordValue")
        virtual Genresult __stdcall GetGlobalRecordValue(unsigned long, unsigned long*) ABI_UNEXPECTED("IMaterialLibrary::GetGlobalRecordValue")
        virtual void* __stdcall CreateAfterMap(const char*, const char*, unsigned char, IDAComponent*) ABI_UNEXPECTED("IMaterialLibrary::CreateAfterMap")
    };

    // The answers of ICamera::ClassifySphere.
    static const int SPHERE_INSIDE = 4;

    struct ICamera : IDAComponent
    {
        virtual const Vector* __stdcall GetPosition() ABI_UNEXPECTED("ICamera::GetPosition")
        virtual const Matrix* __stdcall GetOrientation() ABI_UNEXPECTED("ICamera::GetOrientation")
        virtual int const* __stdcall GetViewport() ABI_UNEXPECTED("ICamera::GetViewport")
        virtual float __stdcall GetHalfFovXDeg() ABI_UNEXPECTED("ICamera::GetHalfFovXDeg")
        virtual float __stdcall GetFovYDeg() ABI_UNEXPECTED("ICamera::GetFovYDeg")
        virtual float __stdcall GetZNear() ABI_UNEXPECTED("ICamera::GetZNear")
        virtual float __stdcall GetZFar() ABI_UNEXPECTED("ICamera::GetZFar")
        virtual float __stdcall GetAspect() ABI_UNEXPECTED("ICamera::GetAspect")
        virtual double __stdcall GetXScaleOverNear() ABI_UNEXPECTED("ICamera::GetXScaleOverNear")
        virtual double __stdcall GetYScaleOverNear() ABI_UNEXPECTED("ICamera::GetYScaleOverNear")
        virtual int __stdcall Project(float*, float*, float*, const Vector*) ABI_UNEXPECTED("ICamera::Project")
        virtual void __stdcall Unproject(Vector*, float, float) ABI_UNEXPECTED_VOID("ICamera::Unproject")
        virtual int __stdcall ClassifySphere(const Vector*, float) ABI_UNEXPECTED("ICamera::ClassifySphere")
        virtual const Transform* __stdcall GetViewTransform() ABI_UNEXPECTED("ICamera::GetViewTransform")
        virtual int __stdcall ProjectVec(Vector*, const Vector*) ABI_UNEXPECTED("ICamera::ProjectVec")
        virtual void GetVelocity(Vector*) ABI_UNEXPECTED_VOID("ICamera::GetVelocity")
        virtual int SetProperty(char const*, char const*) ABI_UNEXPECTED("ICamera::SetProperty")
    };

    struct IRenderer2 : IDAComponent
    {
        virtual int __stdcall QueryGeometry(ArchetypeIndex, float, void*, void*, void*, int*, void*) ABI_UNEXPECTED("IRenderer2::QueryGeometry")
        virtual int __stdcall GetBounds(ArchetypeIndex, float, float*) ABI_UNEXPECTED("IRenderer2::GetBounds")
        virtual int __stdcall GetCentroid(ArchetypeIndex, float, void*) ABI_UNEXPECTED("IRenderer2::GetCentroid")
        virtual int __stdcall NoOp(void*, void*, void*, void*, void*, void*, void*) ABI_UNEXPECTED("IRenderer2::NoOp")
        virtual int __stdcall RenderInstance(void*, InstanceIndex, float, unsigned long, const Transform*, void*) ABI_UNEXPECTED("IRenderer2::RenderInstance")
        // The remaining slots are not called by the module.
    };

    // ------------------------------------------------------------------------------------
    // Deformable2
    // ------------------------------------------------------------------------------------

    enum IkAimFlag
    {
        IK_AIM_TARGET_IS_POINT = 0x1,
        IK_AIM_AXIS_X = 0x4,
        IK_AIM_AXIS_Y = 0x8,
        IK_AIM_AXIS_Z = 0x10,
        IK_AIM_POSITION_TARGET = 0x20,
        IK_AIM_ORIENTATION_TARGET = 0x40,
        IK_AIM_NO_CLAMP = 0x80,
        IK_AIM_KEEP_OUTGOING = 0x100,
    };

    // LockCount joint ids follow the record in memory.
    struct DeformAimDesc
    {
        const char* Name;
        long RootPart;
        long EndPart;
        unsigned long Flags;
        Vector* TargetPos;
        Matrix* TargetOrient;
        float Damping;
        int LockCount;
    };

    struct DeformLODDesc
    {
        IComponentFactory* FileSystem;
        const char* Name;
        float Fraction;
    };

    struct DeformPartDesc
    {
        int LODCount;
        DeformLODDesc* LODs;
        int Field_0x08;
        const char* Path;
        unsigned long Flags;
        unsigned long LODLimit;
    };

    struct DeformPartTable
    {
        int Count;
        DeformPartDesc* Entries;
    };

    // Implemented by the module (CDeformable).
    struct IDeformable : IDAComponent
    {
        virtual Genresult __stdcall Create(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                           void* defaultScript, void* param5) = 0;
        virtual Genresult __stdcall CreateUnused(void*, void*, void*, void*, void*, void*, void*) = 0;
        virtual Genresult __stdcall CreateAlias(void** outInstance, DeformPartTable* parts,
                                                void* forwardSink, void* defaultScript,
                                                void* param5) = 0;
        virtual Genresult __stdcall Destroy(void* instance) = 0;
        virtual Genresult __stdcall Play(void*, int*, void*, void*, void*, void*, void*, void*, void*,
                                         void*, void*) = 0;
        virtual Genresult __stdcall PlayAlt(void*, int*, void*, void*, void*, void*, void*, void*,
                                            void*, void*, InstanceIndex) = 0;
        virtual Genresult __stdcall DestroyAll(void* instance) = 0;
        virtual Genresult __stdcall DestroyHandle(void* instance, int handle) = 0;
        virtual Genresult __stdcall StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                             float blendDuration) = 0;
        virtual Genresult __stdcall StopAim(void* instance, void* node) = 0;
        virtual Genresult __stdcall Slot13(void*) = 0;
        virtual Genresult __stdcall Slot14(void*) = 0;
        virtual Genresult __stdcall SetLOD(void* instance, float dt, int* lodIDs) = 0;
        virtual Genresult __stdcall Draw(void* instance, void* camera, void* lodIDs, void* renderArg,
                                         int* outLOD, unsigned int flags) = 0;
        virtual Genresult __stdcall Slot17(void*, void*, void*, void*) = 0;
        virtual Genresult __stdcall GetFirstBone(void* instance, int* out) = 0;
        virtual Genresult __stdcall SetPosePos(void* instance, const Vector* pos) = 0;
        virtual Genresult __stdcall SetPoseOri(void* instance, const Matrix* ori) = 0;
        virtual Genresult __stdcall Slot21(void*, void*) = 0;
        virtual Genresult __stdcall Slot22(void*, void*) = 0;
        virtual Genresult __stdcall Slot23(void*, void*) = 0;
        virtual Genresult __stdcall SetHeight(void* instance, float height) = 0;
        virtual Genresult __stdcall Slot25(void*, void*, void*, void*) = 0;
        virtual Genresult __stdcall GetListCount(void* instance, int* out) = 0;
        virtual Genresult __stdcall CopyList(void* instance, int* out) = 0;
        virtual Genresult __stdcall Slot28(void*, void*) = 0;
        virtual Genresult __stdcall Slot29(void*, void*, void*, void*, void*, void*, void*, void*,
                                           void*) = 0;
        virtual Genresult __stdcall Slot30(void*, void*) = 0;
        virtual Genresult __stdcall Slot31(void*, void*) = 0;
        virtual Genresult __stdcall Slot32(void*, void*) = 0;
        virtual Genresult __stdcall Slot33(void*, void*, void*) = 0;
        virtual Genresult __stdcall Slot34(void*, void*, void*, void*) = 0;
        virtual Genresult __stdcall GetOffset(void* instance, float* out) = 0;
        virtual Genresult __stdcall WalkHardpoints(void* instance, void* userFn, void* userData) = 0;
        virtual Genresult __stdcall GetMeshStats(void* instance, unsigned int* out) = 0;
        virtual Genresult __stdcall GetBoundSphere(void* instance, float* outRadius,
                                                   Vector* outCenter) = 0;
    };

    // Records of Deformable2Internal.h that reach the test: a UV-deformed face group's
    // MaterialSubmitContext::MaterialContext points at a UVDeformBinding, whose Record points
    // into the mesh's UV deformation rows.
    struct UVDeformRecord
    {
        int BoneID;
        int VertexCount;
        float PlaneDistance;
        float BoneXToU;
        float BoneYToV;
        float MinDu;
        float MaxDu;
        float MinDv;
        float MaxDv;
    };
    static_assert(sizeof(UVDeformRecord) == 0x24, "UVDeformRecord");

    struct UVDeformBinding
    {
        UVDeformRecord* Record;
        void* Bone;
        unsigned long EyeUVTransformCount;
    };

    // Interface names (DACOM/IIDs.h).
    static const char IID_IEngine[] = "1.11_IEngine";
    static const char IID_IEngineComponent[] = "1.11_IEngineComponent";
    static const char IID_IDeformable[] = "1.11_IDeformable";
    static const char IID_IAnimation2[] = "1.11_IAnimation2";
    static const char IID_IChannel[] = "1.11_IChannel";
    static const char IID_IRenderer[] = "1.11_IRenderer";
    static const char IID_IHardpoint[] = "1.11_IHardpoint";
    static const char IID_IRenderPipeline8B[] = "1.11_IRenderPipeline8B";
    static const char IID_IMaterialLibrary[] = "1.11_IMaterialLibrary";
    static const char IID_IRPVertexBuffer[] = "1.11_IRPVertexBuffer";
    static const char IID_IRPIndexBuffer[] = "1.11_IRPIndexBuffer";
} // namespace abi
