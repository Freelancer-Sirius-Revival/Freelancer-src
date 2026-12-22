// The object ids of the player's group.
//
// Retail: freelancer.exe, the formation member list.

#include "PlayerGroup.h"

#include <vector>

// Types and helpers local to this file.
namespace
{
    struct FormationMemberList
    {
        std::vector<unsigned> Items;
    };
    FormationMemberList s_FormationMembers;
} // namespace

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

// 0 for an index out of range.
// Retail: 0x004c58b0
unsigned GetFormationMemberID(unsigned index)
{
    if (index >= s_FormationMembers.Items.size())
        return 0;
    return s_FormationMembers.Items[index];
}
