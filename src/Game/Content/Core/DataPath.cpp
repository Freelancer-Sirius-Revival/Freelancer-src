// OpenContentDataINI, ReadQuaternion and PlaceFacingAnchor.
//
// Retail: Content.dll.

#include "ContentInternal.h"
#include "StaticIDs.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "ReadFile/ReadFile.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <stdlib.h>

// Retail: 0x06f24280
bool __cdecl OpenContentDataINI(char const* relativePath, INIReader* reader)
{
    char dataDir[MAX_PATH];
    char fullPath[MAX_PATH];
    IFileSystem* dataFileSystem = pub::GetDataPath();
    dataFileSystem->GetFileSysPath(dataDir, MAX_PATH);
    _makepath(fullPath, nullptr, dataDir, relativePath, nullptr);
    return reader->Open(fullPath, false);
}

Quaternion ReadQuaternion(INIReader& reader, unsigned int first)
{
    Quaternion quat;
    quat.w = reader.GetValueFloat(first);
    quat.x = reader.GetValueFloat(first + 1);
    quat.y = reader.GetValueFloat(first + 2);
    quat.z = reader.GetValueFloat(first + 3);
    if (quat.w != 0.0f || quat.x != 0.0f || quat.y != 0.0f || quat.z != 0.0f)
        return quat;

    g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: %s: [%s] %s: the orientation is 0, 0, 0, 0; 1, 0, 0, 0 is used\n",
            __FILE__, __LINE__, reader.GetFileName(), reader.GetHeaderPtr(), reader.GetLinePtr());
    quat.w = 1.0f;
    return quat;
}

void GetRelativeSpawnPosition(Transform const& anchor, float heading, float range, Vector& position)
{
    Vector offset = {(float)(std::cos((double)heading) * range), 0.0f,
                     (float)(-(std::sin((double)heading) * range))};
    position = TransformPoint(anchor, offset);
}

// Retail: 0x06f243d0
void __cdecl PlaceFacingAnchor(Transform const* anchor, float const* heading, float const* range,
                               Transform* out)
{
    Vector position;
    GetRelativeSpawnPosition(*anchor, *heading, *range, position);
    out->translation = position;

    // The order of the terms in each sum decides the last bit of the orientation of a created
    // object.
    float forwardX = (float)((double)out->translation.x - anchor->translation.x);
    float forwardY = (float)((double)out->translation.y - anchor->translation.y);
    float forwardZ = (float)((double)out->translation.z - anchor->translation.z);
    double inverse = 1.0 / std::sqrt(((double)forwardY * forwardY +
                                      (double)forwardZ * forwardZ) +
                                     (double)forwardX * forwardX);
    forwardX = (float)(forwardX * inverse);
    forwardY = (float)(forwardY * inverse);
    forwardZ = (float)(forwardZ * inverse);

    double const zero = 0.0f;
    double const yZero = forwardY * zero;
    float rightX = (float)(forwardZ - yZero);
    float rightY = (float)(forwardX * zero - forwardZ * zero);
    float rightZ = (float)(yZero - forwardX);

    inverse = 1.0 / std::sqrt(((double)rightZ * rightZ +
                               (double)rightY * rightY) +
                              (double)rightX * rightX);
    rightX = (float)(rightX * inverse);
    rightY = (float)(rightY * inverse);
    rightZ = (float)(rightZ * inverse);

    float const upX = (float)(-((double)forwardZ * rightY -
                                           (double)forwardY * rightZ));
    float const upY = (float)(-((double)rightZ * forwardX -
                                           (double)forwardZ * rightX));
    float const upZ = (float)(-((double)forwardY * rightX -
                                           (double)rightY * forwardX));

    out->rotation.e[0][0] = rightX;
    out->rotation.e[0][1] = upX;
    out->rotation.e[0][2] = forwardX;
    out->rotation.e[1][0] = rightY;
    out->rotation.e[1][1] = upY;
    out->rotation.e[1][2] = forwardY;
    out->rotation.e[2][0] = rightZ;
    out->rotation.e[2][1] = upZ;
    out->rotation.e[2][2] = forwardZ;
}
