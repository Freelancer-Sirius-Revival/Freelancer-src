// IAction and ActionDB.
//
// Retail: Common.dll.

#include "Common/Equip.h"
#include "Common/ActionDB.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Retail: 0x06287720
IAction::IAction()
{
    Next = nullptr;
}

// Retail: 0x0629ff20
IAction::~IAction()
{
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
const char* IAction::GetID() const
{
    return "";
}

// Retail: 0x062877e0
ActionDB::ActionDB()
    : m_Head(nullptr)
    , m_Tail(nullptr)
{
}

// Retail: 0x062a00c0
ActionDB::~ActionDB()
{
    Free();
}

// Retail: 0x0629ff30
void ActionDB::Add(IAction* action)
{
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

// An action can remove itself in Update.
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

// A null action returns true.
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
    const bool result = (curr == action);
    delete action;
    return result;
}

// Retail: 0x062a0030
IAction* ActionDB::Find(const char* name) const
{
    for (IAction* curr = m_Head; curr != nullptr; curr = curr->Next)
    {
        const char* actionID = curr->GetID();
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
    for (const IAction* curr = m_Head; curr != nullptr; curr = curr->Next)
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
