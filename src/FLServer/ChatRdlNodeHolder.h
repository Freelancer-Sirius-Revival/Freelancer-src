// Rich-text list helpers of the three chat dialogs (account, star system, universe).
//
// Retail: FLServer.exe, the RenderDisplayList header's list insert, expanded in each handler.

#pragma once

#include "Common/RenderDisplayList.h"

// Owns one node.
struct ChatRdlNodeHolder
{
    explicit ChatRdlNodeHolder(CRDLNode* node)
        : Node(node)
    {
    }

    ~ChatRdlNodeHolder()
    {
        if (Node != nullptr)
        {
            delete Node;
            Node = nullptr;
        }
    }

    ChatRdlNodeHolder(const ChatRdlNodeHolder&) = delete;
    ChatRdlNodeHolder& operator=(const ChatRdlNodeHolder&) = delete;

    CRDLNode* Node;
};

// Appends a clone of value's node to rdl.
void AppendChatRdlNode(RenderDisplayList& rdl, const ChatRdlNodeHolder& value);

// Appends a style node and a text node to rdl.
void AppendChatStyledText(RenderDisplayList& rdl, unsigned short styleID, const wchar_t* text);
