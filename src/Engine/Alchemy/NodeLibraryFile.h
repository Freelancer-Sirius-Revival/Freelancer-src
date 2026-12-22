// The declarations of the ALE node-library readers and writers.
//
// Not standalone: included from Shared.h after AlchemyInternal.h, whose declarations it
// relies on.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#pragma once

namespace AlchemyImpl
{
    extern const unsigned long ALE_VERSION10_BITS;
    extern const unsigned long ALE_VERSION11_BITS; // 1.1f

    IGenericFx* AsFXNode(void* node);
    IDAComponent* CallGetAttachParent(void* node);
    IDAComponent* CallGetFirstChild(void* node);
    IDAComponent* CallGetNextSibling(void* node);
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child);
    // The properties of a node in the node library, which end with the type NODE_LIB_TYPE_END:
    // each has a type (16 bits), the hash of its name and the value. Returns -1 when the stream
    // ends before.
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits);
    // The node's class name and its properties in the same form.
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node);
}
