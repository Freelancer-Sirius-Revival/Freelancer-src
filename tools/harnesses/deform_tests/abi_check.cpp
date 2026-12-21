// Compares the layouts of deform_abi.h with the headers in src/include and with
// Deformable2Internal.h. The runner compiles this file on its own (no link) and only warns when it
// fails: a failure means that the test's copy of an interface record is out of date, or that a
// name in src changed (then this file needs the new name, the test does not).

#include "Deformable2Internal.h"

#include "deform_abi.h"

#define SAME_SIZE(a, b) static_assert(sizeof(a) == sizeof(b), #a " and " #b " differ in size")

SAME_SIZE(abi::EngineComponentDesc, EngineComponentDesc);
SAME_SIZE(abi::NameKey, NameKey);
SAME_SIZE(abi::FileSystemDesc, FileSystemDesc);
SAME_SIZE(abi::EngineJointBlock, EngineJointBlock);
SAME_SIZE(abi::ChannelBinding, ChannelBinding);
SAME_SIZE(abi::ChannelPlayHeader, ChannelPlayHeader);
SAME_SIZE(abi::RpLockedSurface, RpLockedSurface);
SAME_SIZE(abi::RpVertexStream, RpVertexStream);
SAME_SIZE(abi::RpVertexSrcDesc, RpVertexSrcDesc);
SAME_SIZE(abi::VBListing, VBListing);
SAME_SIZE(abi::IBScratch, IBScratch);
SAME_SIZE(abi::MaterialSubmitContext, MaterialSubmitContext);
SAME_SIZE(abi::DeformAimDesc, DeformAimDesc);
SAME_SIZE(abi::DeformLODDesc, DeformLODDesc);
SAME_SIZE(abi::DeformPartDesc, DeformPartDesc);
SAME_SIZE(abi::DeformPartTable, DeformPartTable);
SAME_SIZE(abi::UVDeformRecord, UVDeformRecord);
SAME_SIZE(abi::UVDeformBinding, UVDeformBinding);

static_assert(offsetof(abi::EngineJointBlock, ParentPos) == offsetof(EngineJointBlock, ParentPos),
              "EngineJointBlock.ParentPos");
static_assert(offsetof(abi::EngineJointBlock, Orient) == offsetof(EngineJointBlock, Orient),
              "EngineJointBlock.Orient");
static_assert(offsetof(abi::RpVertexSrcDesc, Tex) == offsetof(RpVertexSrcDesc, Tex), "RpVertexSrcDesc.Tex");
static_assert(offsetof(abi::RpVertexSrcDesc, SrcCount) == offsetof(RpVertexSrcDesc, SrcCount),
              "RpVertexSrcDesc.SrcCount");
static_assert(offsetof(abi::MaterialSubmitContext, MaterialContext) ==
                  offsetof(MaterialSubmitContext, MaterialContext),
              "MaterialSubmitContext.MaterialContext");
static_assert(offsetof(abi::DeformAimDesc, LockCount) == offsetof(DeformAimDesc, LockCount),
              "DeformAimDesc.LockCount");
static_assert(offsetof(abi::DeformPartDesc, LODLimit) == offsetof(DeformPartDesc, LODLimit),
              "DeformPartDesc.LODLimit");
static_assert(offsetof(abi::UVDeformBinding, EyeUVTransformCount) ==
                  offsetof(UVDeformBinding, EyeUVTransformCount),
              "UVDeformBinding.EyeUVTransformCount");
