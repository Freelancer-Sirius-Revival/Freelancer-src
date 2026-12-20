// The vector behind the player's group: clear, push_back, size and bounds-checked at. Declared
// in PlayerGroup.h.
//
// Retail: freelancer.exe, the formation member list.

#include "PlayerGroup.h"

#include <vector>

// Types and helpers local to this file.
namespace
{
    // A vector of object ids. Read by CHUD_ContactList and the HUD target through the count and
    // id getters; IClientImpl::SendServerMiscObjUpdateFormation clears and fills it.
    struct FormationMemberList
    {
        // The original's leading flag byte was here; nothing wrote or read it.
        std::vector<unsigned> Items;
    };
    FormationMemberList s_FormationMembers;
} // namespace

// clear() without releasing storage.
// Retail: 0x004c5680
void ClearFormationMembers()
{
    s_FormationMembers.Items.clear();
}

// Retail: 0x004c56b0
void AddFormationMember(unsigned objectID)
{
    s_FormationMembers.Items.push_back(objectID);
}

// Retail: 0x004c5890
unsigned GetFormationMemberCount()
{
    return (unsigned)s_FormationMembers.Items.size();
}

// Out of range gives 0. A negative int converts to an unsigned above any size,
// so the one unsigned compare covers both bounds.
// Retail: 0x004c58b0
unsigned GetFormationMemberID(unsigned index)
{
    if (index >= s_FormationMembers.Items.size())
        return 0;
    return s_FormationMembers.Items[index];
}
