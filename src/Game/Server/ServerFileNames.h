// The names in the files of Server that give no warning although the checking reader does not ask
// for them. One table per kind of file, see INIReader::WarnUnknownNames.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/INIReader.h"

// Fuses (ServerFuse.cpp). The client has its own actions (ClientFuse.cpp).
inline constexpr UnreadName FUSE_NAMES[] = {
    {READ_NOWHERE, "destroy_group", "dmg_hp"},
    {READ_NOWHERE, "destroy_group", "dmg_obj"},
    {READ_NOWHERE, "destroy_group", "separable"},
    {READ_NOWHERE, "fuse", "LODranges"},

    {READ_ELSEWHERE, "start_cam_particles", WHOLE_SECTION},
    {READ_ELSEWHERE, "start_effect", WHOLE_SECTION},
    {READ_ELSEWHERE, "start_explosion", WHOLE_SECTION},
};
