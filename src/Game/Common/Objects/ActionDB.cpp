// IAction, the action interface, and ActionDB, the list of actions running on an object.
//
// IAction has its own operator new and delete. ActionDB adds, updates each frame, removes and
// finds actions by name. LaneAction.h and LaunchAction.h declare CLaneAction,
// CLaunchAction and CJumpInAction.
//
// Retail: Common.dll.

#include "Common/Equip.h"
#include "Common/ActionDB.h"

#include <cstdlib>
#include <cstring>
#include <new>

// ============================================================================
// IAction
// ============================================================================

// Retail: 0x06287720
IAction::IAction()
{
    Next = nullptr;
}

// Retail: 0x06287730
IAction::IAction(IAction const& other)
{
    Next = other.Next;
}

// Retail: 0x0629ff20
IAction::~IAction()
{
}

// Retail: 0x06287760
IAction& IAction::operator=(IAction const& other)
{
    // No self test.
    Next = other.Next;
    return *this;
}

// Retail: 0x062fd560
void* IAction::operator new(size_t size)
{
    return malloc(size);
}

// Retail: 0x062fd570
void IAction::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x0629ff10
char const* IAction::GetID() const
{
    return "";
}

// ============================================================================
// ActionDB
// ============================================================================

// Retail: 0x062877e0
ActionDB::ActionDB()
    : m_Head(nullptr)
    , m_Tail(nullptr)
{
}

// The original exports the destructor and Free as one shared body.
// Retail: 0x062a00c0
ActionDB::~ActionDB()
{
    Free();
}

// Both lists now own the same actions, risking double deletion. The old list is abandoned.
// Retail: 0x06280ee0
ActionDB& ActionDB::operator=(ActionDB const& other)
{
    m_Head = other.m_Head;
    m_Tail = other.m_Tail;
    return *this;
}

// Append the action as supplied. The caller must pass an unlinked action.
// Retail: 0x0629ff30
void ActionDB::Add(IAction* action)
{
    // No null test; action->Next is left as is (the constructor and Remove() zero it).
    if (m_Tail != nullptr)
    {
        m_Tail->Next = action;
        m_Tail = action;
    }
    else
    {
        m_Head = action;
        m_Tail = action;
    }
}

// Cache the successor before each callback and delete actions that return false.
// Retail: 0x0629ff50
void ActionDB::Update(float dt)
{
    IAction* current = m_Head;
    while (current != nullptr)
    {
        IAction* next = current->Next;
        bool keep = current->Update(dt);
        if (!keep)
        {
            Remove(current);
        }
        current = next;
    }
}

// Delete even an unlisted action. A null argument matches the end of the list and returns true.
// Retail: 0x0629ffd0
bool ActionDB::Remove(IAction* action)
{
    IAction* prev = nullptr;
    IAction* curr = m_Head;
    while (curr != nullptr)
    {
        if (curr == action)
        {
            IAction* const next = curr->Next;
            if (prev != nullptr)
            {
                prev->Next = next;
            }
            else
            {
                m_Head = next;
            }
            if (curr == m_Tail)
            {
                m_Tail = prev;
            }
            action->Next = nullptr;
            break;
        }
        prev = curr;
        curr = curr->Next;
    }
    bool const result = (curr == action);
    delete action;
    return result;
}

// Retail: 0x062a0030
IAction* ActionDB::Find(char const* name) const
{
    // No null test on either string.
    for (IAction* curr = m_Head; curr != nullptr; curr = curr->Next)
    {
        char const* actionID = curr->GetID();
        if (strcmp(name, actionID) == 0)
        {
            return curr;
        }
    }
    return nullptr;
}

// Retail: 0x062a00a0
int ActionDB::GetActionCount() const
{
    int count = 0;
    for (IAction* curr = m_Head; curr != nullptr; curr = curr->Next)
    {
        ++count;
    }
    return count;
}

// Retail: 0x062a00c0
void ActionDB::Free()
{
    IAction* curr = m_Head;
    while (curr != nullptr)
    {
        IAction* next = curr->Next;
        delete curr;
        curr = next;
    }
    m_Head = nullptr;
    m_Tail = nullptr;
}
