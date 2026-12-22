// Reading and writing the nodes of a .ale file.
//
// Not standalone: included from Shared.h after AlchemyInternal.h, whose declarations it relies on.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#pragma once

namespace AlchemyImpl
{
    extern const unsigned long ALE_VERSION10_BITS;
    extern const unsigned long ALE_VERSION11_BITS;

    IGenericFx* AsFXNode(void* node);
    IDAComponent* CallGetAttachParent(void* node);
    IDAComponent* CallGetFirstChild(void* node);
    IDAComponent* CallGetNextSibling(void* node);
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child);
    // Every property has a type (16 bits), the hash of its name (32 bits) and a value. The type
    // NODE_LIB_TYPE_END ends the node. Returns -1 when the stream ends before.
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits);
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node);
}
