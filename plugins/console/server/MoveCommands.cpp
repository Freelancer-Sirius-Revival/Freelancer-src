// The movement commands of the console: pos, posr, rot, rotr, jump, base and system, the position
// bookmarks of pos and its clipboard forms.
//
// A move to another system is a system switch without a gate (MovePlayer of the plugin
// interface). The server has the objects of a system only while a player is in it, so a move to
// an object of another system first takes the ship there and places it at the object once it has
// arrived.
//
// Decomp-only: no retail counterpart.

#include "ConsoleServer.h"
#include "ConsoleCommands.h"

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Server/SpaceObjInfo.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Math/Math3D.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <cwchar>
#include <cwctype>

namespace ConsoleServer
{
    namespace
    {
        // Bookmark 0 is the place before the last move; pos =N sets 1 to 9.
        const unsigned int BOOKMARK_COUNT = 10;
        // Below this, the matrix is at pitch +-90 degrees and yaw and roll share one axis.
        const double GIMBAL_LIMIT = 1.0 / 524288.0;
        // A docking ring: the ship stops beside the ring's arm rather than inside it.
        const float DOCKING_RING_SIDE_OFFSET = 98.0f;
        // The distance a planet, moon or sun keeps from the ship beyond its radius when the
        // toggle between one and two radii decides.
        const float PLANET_MARGIN = 2.0f;

        struct Placement
        {
            StarSystemID SystemID;
            Vector Position;
            Matrix Orientation;
        };

        struct Bookmark
        {
            bool Set;
            Placement Place;
        };

        Bookmark s_Bookmarks[BOOKMARK_COUNT];

        // A move to an object of another system, waiting for the ship to arrive there.
        struct PendingJump
        {
            GameClientID Player;  // NO_CLIENT_ID: none waits
            StarSystemID SystemID;
            WorldObjectID ObjectID;
            unsigned long long StartTicks;  // GetTickCount64 when the move started
        };

        PendingJump s_PendingJump = {};

        // A ship that has not arrived within this time does not jump to the object any more.
        const unsigned long long PENDING_JUMP_TIMEOUT_MS = 60000;

        const double DEGREES_PER_RADIAN = 57.29577951308232;

        // ---- Matrix helpers: the columns are the ship's right, up and backward axes. ----

        Vector Column(const Matrix& m, int index)
        {
            Vector v;
            v.x = m.e[0][index];
            v.y = m.e[1][index];
            v.z = m.e[2][index];
            return v;
        }

        void MoveAlong(Vector& position, const Matrix& m, int column, float distance)
        {
            const Vector axis = Column(m, column);
            position.x += axis.x * distance;
            position.y += axis.y * distance;
            position.z += axis.z * distance;
        }

        void MoveRight(Vector& position, const Matrix& m, float distance)
        {
            MoveAlong(position, m, 0, distance);
        }

        void MoveUp(Vector& position, const Matrix& m, float distance)
        {
            MoveAlong(position, m, 1, distance);
        }

        void MoveForward(Vector& position, const Matrix& m, float distance)
        {
            MoveAlong(position, m, 2, -distance);
        }

        // The orientation facing backward, the up axis kept.
        void TurnAround(Matrix& m)
        {
            for (int row = 0; row < 3; ++row)
            {
                m.e[row][0] = -m.e[row][0];
                m.e[row][2] = -m.e[row][2];
            }
        }

        float DistanceSquared(const Vector& a, const Vector& b)
        {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            return dx * dx + dy * dy + dz * dz;
        }

        // An angle in degrees as the output shows it: two decimals, no -0, 180 for -180.
        double ShownAngle(double radians)
        {
            double degrees = std::floor(radians * DEGREES_PER_RADIAN * 100.0 + 0.5) / 100.0;
            if (degrees == 0.0 || degrees == -0.0)
                degrees = 0.0;
            if (degrees == -180.0)
                degrees = 180.0;
            return degrees;
        }

        // Pitch, yaw and roll in degrees of an orientation (EulerMatrix's angles).
        Vector EulerAngles(const Matrix& m)
        {
            const double horizontal = std::hypot((double)m.e[0][0], (double)m.e[1][0]);
            double pitch = 0.0;
            double roll = 0.0;
            const double yaw = std::atan2(-(double)m.e[2][0], horizontal);
            if (horizontal > GIMBAL_LIMIT)
            {
                pitch = std::atan2((double)m.e[2][1], (double)m.e[2][2]);
                roll = std::atan2((double)m.e[1][0], (double)m.e[0][0]);
            }
            else
            {
                pitch = std::atan2(-(double)m.e[1][2], (double)m.e[1][1]);
            }
            Vector angles;
            angles.x = (float)ShownAngle(pitch);
            angles.y = (float)ShownAngle(yaw);
            angles.z = (float)ShownAngle(roll);
            return angles;
        }

        // ---- The player's ship ----

        // The ship's place in space, else false after an error line.
        bool CurrentPlace(Placement& place, WorldObjectID& ship)
        {
            DecompPlayerInfo info = {sizeof(info)};
            if (Server().GetPlayer((unsigned int)Player(), &info) == 0 || info.ShipID == 0)
            {
                Print(COLOUR_ERROR, L"Not in space.");
                return false;
            }
            ship = (WorldObjectID)info.ShipID;
            place.SystemID = (StarSystemID)info.SystemID;
            pub::SpaceObj::GetLocation(ship, place.Position, place.Orientation);
            return true;
        }

        // Moves the ship, else false after an error line. A move to another system ends a moment
        // later, when the client has switched.
        bool MoveShip(const Placement& to)
        {
            float orientation[9];
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                    orientation[row * 3 + column] = to.Orientation.e[row][column];
            }
            const float position[3] = {to.Position.x, to.Position.y, to.Position.z};
            if (Server().MovePlayer((unsigned int)Player(), (unsigned int)to.SystemID, position, orientation) == 0)
            {
                Print(COLOUR_ERROR, L"The ship could not be moved.");
                return false;
            }
            return true;
        }

        // Moves the ship; bookmark 0 keeps the place it leaves.
        bool MoveTo(const Placement& from, const Placement& to)
        {
            if (!MoveShip(to))
                return false;
            if (to.SystemID != from.SystemID || DistanceSquared(from.Position, to.Position) != 0.0f)
            {
                s_Bookmarks[0].Set = true;
                s_Bookmarks[0].Place = from;
            }
            return true;
        }

        void SystemName(StarSystemID systemID, wchar_t* out, size_t capacity)
        {
            const Universe::ISystem* const system = Universe::GetSystem(systemID);
            if (system == nullptr)
            {
                swprintf(out, capacity, L"%08x", (unsigned int)systemID);
                return;
            }
            if (!GetResourceText((unsigned int)system->StridName, out, capacity))
                MultiByteToWideChar(CP_ACP, 0, system->Nickname.Value, -1, out, (int)capacity);
        }

        void PrintPosition(const Vector& position)
        {
            Printf(COLOUR_TEXT, L"pos = %g, %g, %g", (double)position.x, (double)position.y,
                   (double)position.z);
        }

        void PrintRotation(const Matrix& orientation)
        {
            const Vector angles = EulerAngles(orientation);
            Printf(COLOUR_TEXT, L"rotate = %g, %g, %g", (double)angles.x, (double)angles.y,
                   (double)angles.z);
        }

        // Up to count numbers separated by commas, or by blanks when there is no comma. An empty
        // component (two commas) keeps its value; given marks the ones written. Returns the
        // number of components, or -1 after an error line.
        int ParseValues(const wchar_t* text, double* values, bool* given, int count)
        {
            for (int index = 0; index < count; ++index)
                given[index] = false;
            const bool commas = wcschr(text, L',') != nullptr;
            const wchar_t separator = commas ? L',' : L' ';
            int index = 0;
            while (*text != L'\0')
            {
                if (index == count)
                {
                    Printf(COLOUR_ERROR, L"At most %d values.", count);
                    return -1;
                }
                wchar_t part[64];
                size_t length = 0;
                while (*text != L'\0' && *text != separator && (commas || *text != L'\t'))
                {
                    if (length + 1 < sizeof(part) / sizeof(part[0]))
                        part[length++] = *text;
                    ++text;
                }
                part[length] = L'\0';
                if (*text != L'\0')
                    ++text;
                if (!commas)
                {
                    while (*text == L' ' || *text == L'\t')
                        ++text;
                }
                const wchar_t* start = part;
                while (*start == L' ' || *start == L'\t')
                    ++start;
                if (*start != L'\0')
                {
                    if (!Console::ParseNumber(start, values[index]))
                    {
                        Printf(COLOUR_ERROR, L"Not a number: %s", start);
                        return -1;
                    }
                    given[index] = true;
                }
                ++index;
            }
            return index;
        }

        // ---- Bookmarks ----

        void ListBookmarks()
        {
            Print(COLOUR_INFO, L"Bookmarks");
            bool any = false;
            for (unsigned int index = 0; index < BOOKMARK_COUNT; ++index)
            {
                const Bookmark& mark = s_Bookmarks[index];
                if (!mark.Set)
                    continue;
                any = true;
                wchar_t name[128];
                SystemName(mark.Place.SystemID, name, sizeof(name) / sizeof(name[0]));
                Printf(COLOUR_TEXT, L"%u = %s, %g, %g, %g", index, name,
                       (double)mark.Place.Position.x, (double)mark.Place.Position.y,
                       (double)mark.Place.Position.z);
            }
            if (!any)
                Print(COLOUR_TEXT, L"None");
        }

        // pos =, pos =N and pos N. Returns false when args is not a bookmark form.
        bool BookmarkCommand(const wchar_t* args)
        {
            const bool store = args[0] == L'=';
            const wchar_t* digits = store ? args + 1 : args;
            if (store && *digits == L'\0')
            {
                ListBookmarks();
                return true;
            }
            if (!iswdigit(digits[0]) || digits[1] != L'\0')
                return false;
            const unsigned int index = (unsigned int)(digits[0] - L'0');
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (store)
            {
                if (index == 0)
                {
                    Print(COLOUR_ERROR, L"Bookmark 0 is the place before the last move.");
                    return true;
                }
                if (!CurrentPlace(here, ship))
                    return true;
                s_Bookmarks[index].Set = true;
                s_Bookmarks[index].Place = here;
                Print(COLOUR_TEXT, L"Bookmark set.");
                return true;
            }
            if (!s_Bookmarks[index].Set)
            {
                Print(COLOUR_ERROR, L"Bookmark not set.");
                return true;
            }
            if (!CurrentPlace(here, ship))
                return true;
            const Placement target = s_Bookmarks[index].Place;
            if (MoveTo(here, target))
                PrintPosition(target.Position);
            return true;
        }

        // ---- pos, posr, rot, rotr ----

        // pos and posr: x, y, z and optionally pitch, yaw, roll.
        void MovePosition(const wchar_t* args, bool relative)
        {
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            if (*args == L'\0')
            {
                PrintPosition(here.Position);
                PrintRotation(here.Orientation);
                return;
            }
            double values[6];
            bool given[6];
            const int count = ParseValues(args, values, given, 6);
            if (count < 0)
                return;
            Placement target = here;
            float* const axes[3] = {&target.Position.x, &target.Position.y, &target.Position.z};
            for (int index = 0; index < 3 && index < count; ++index)
            {
                if (given[index])
                    *axes[index] = relative ? *axes[index] + (float)values[index] : (float)values[index];
            }
            const bool rotation = count > 3;
            if (rotation)
            {
                Vector angles = EulerAngles(here.Orientation);
                float* const turns[3] = {&angles.x, &angles.y, &angles.z};
                for (int index = 0; index < 3 && index + 3 < count; ++index)
                {
                    if (given[index + 3])
                    {
                        const float value = (float)values[index + 3];
                        *turns[index] = relative ? *turns[index] + value : value;
                    }
                }
                target.Orientation = EulerMatrix(angles);
            }
            if (!MoveTo(here, target))
                return;
            PrintPosition(target.Position);
            if (rotation)
                PrintRotation(target.Orientation);
        }

        // The system's nickname, or its id in hex when the universe does not have it.
        void SystemNickname(StarSystemID systemID, wchar_t* out, size_t capacity)
        {
            const Universe::ISystem* const system = Universe::GetSystem(systemID);
            if (system == nullptr)
                swprintf(out, capacity, L"%08x", (unsigned int)systemID);
            else
                MultiByteToWideChar(CP_ACP, 0, system->Nickname.Value, -1, out, (int)capacity);
        }

        // Unicode text on the Windows clipboard. The server part runs in the game's process.
        bool SetClipboardText(const wchar_t* text)
        {
            const size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
            const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (memory == nullptr)
                return false;
            void* const data = GlobalLock(memory);
            if (data == nullptr)
            {
                GlobalFree(memory);
                return false;
            }
            memcpy(data, text, bytes);
            GlobalUnlock(memory);
            if (!OpenClipboard(GetActiveWindow()))
            {
                GlobalFree(memory);
                return false;
            }
            EmptyClipboard();
            const bool set = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            CloseClipboard();
            // The clipboard owns the memory once it is set.
            if (!set)
                GlobalFree(memory);
            return set;
        }

        bool GetClipboardText(wchar_t* out, size_t capacity)
        {
            out[0] = L'\0';
            if (!OpenClipboard(GetActiveWindow()))
                return false;
            bool found = false;
            const HANDLE memory = GetClipboardData(CF_UNICODETEXT);
            if (memory != nullptr)
            {
                const wchar_t* const data = static_cast<const wchar_t*>(GlobalLock(memory));
                if (data != nullptr)
                {
                    wcsncpy_s(out, capacity, data, _TRUNCATE);
                    GlobalUnlock(memory);
                    found = true;
                }
            }
            CloseClipboard();
            return found;
        }

        // pos copy: "<system nickname> x, y, z, pitch, yaw, roll" on the clipboard.
        void CopyPosition()
        {
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            wchar_t nickname[64];
            SystemNickname(here.SystemID, nickname, sizeof(nickname) / sizeof(nickname[0]));
            const Vector angles = EulerAngles(here.Orientation);
            wchar_t text[256];
            swprintf(text, sizeof(text) / sizeof(text[0]), L"%s %g, %g, %g, %g, %g, %g", nickname,
                     (double)here.Position.x, (double)here.Position.y, (double)here.Position.z,
                     (double)angles.x, (double)angles.y, (double)angles.z);
            if (!SetClipboardText(text))
            {
                Print(COLOUR_ERROR, L"The clipboard could not be written.");
                return;
            }
            Printf(COLOUR_TEXT, L"Copied: %s", text);
        }

        // pos clip: moves to the text of pos copy on the clipboard, in any system; without the
        // angles the orientation stays.
        void MoveToClipboard()
        {
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            wchar_t text[256];
            GetClipboardText(text, sizeof(text) / sizeof(text[0]));
            size_t length = wcslen(text);
            while (length > 0 && iswspace(text[length - 1]))
                text[--length] = L'\0';
            const wchar_t* rest = text;
            while (iswspace(*rest))
                ++rest;
            wchar_t word[64];
            TakeWord(rest, word, sizeof(word) / sizeof(word[0]));
            const Universe::ISystem* const system =
                word[0] != L'\0' ? Universe::GetSystem((StarSystemID)NicknameID(word)) : nullptr;
            double values[6];
            bool given[6];
            const int count = system != nullptr ? ParseValues(rest, values, given, 6) : -1;
            if (count < 3 || !given[0] || !given[1] || !given[2])
            {
                Print(COLOUR_ERROR, L"The clipboard holds no position of pos copy.");
                return;
            }
            Placement target = here;
            target.SystemID = system->NicknameID;
            target.Position.x = (float)values[0];
            target.Position.y = (float)values[1];
            target.Position.z = (float)values[2];
            if (count > 3)
            {
                Vector angles = EulerAngles(here.Orientation);
                float* const turns[3] = {&angles.x, &angles.y, &angles.z};
                for (int index = 0; index + 3 < count; ++index)
                {
                    if (given[index + 3])
                        *turns[index] = (float)values[index + 3];
                }
                target.Orientation = EulerMatrix(angles);
            }
            if (!MoveTo(here, target))
                return;
            if (target.SystemID != here.SystemID)
            {
                wchar_t nickname[64];
                SystemNickname(target.SystemID, nickname, sizeof(nickname) / sizeof(nickname[0]));
                Printf(COLOUR_TEXT, L"system = %s", nickname);
            }
            PrintPosition(target.Position);
        }

        void CommandPos(const wchar_t* args)
        {
            if (_wcsicmp(args, L"copy") == 0)
            {
                CopyPosition();
                return;
            }
            if (_wcsicmp(args, L"clip") == 0)
            {
                MoveToClipboard();
                return;
            }
            if (BookmarkCommand(args))
                return;
            MovePosition(args, false);
        }

        void CommandPosRelative(const wchar_t* args)
        {
            MovePosition(args, true);
        }

        // rot and rotr: pitch, yaw, roll.
        void Rotate(const wchar_t* args, bool relative)
        {
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            if (*args == L'\0')
            {
                PrintRotation(here.Orientation);
                return;
            }
            double values[3];
            bool given[3];
            const int count = ParseValues(args, values, given, 3);
            if (count < 0)
                return;
            Vector angles = EulerAngles(here.Orientation);
            float* const turns[3] = {&angles.x, &angles.y, &angles.z};
            for (int index = 0; index < count; ++index)
            {
                if (given[index])
                {
                    const float value = (float)values[index];
                    *turns[index] = relative ? *turns[index] + value : value;
                }
            }
            Placement target = here;
            target.Orientation = EulerMatrix(angles);
            if (MoveTo(here, target))
                PrintRotation(target.Orientation);
        }

        void CommandRot(const wchar_t* args)
        {
            Rotate(args, false);
        }

        void CommandRotRelative(const wchar_t* args)
        {
            Rotate(args, true);
        }

        // ---- jump ----

        // Finds an object of the system by its nickname id (ExactID not 0), by part of its name
        // (case kept) or, after ~, by part of its nickname (case ignored); skip counts matches
        // to pass over. The universe has the objects of every system, so the system need not be
        // loaded.
        struct ObjectSearch
        {
            WorldObjectID ExactID;
            const wchar_t* Text;
            bool ByNickname;
            unsigned int Skip;
            WorldObjectID Found;

            void Search(StarSystemID systemID)
            {
                const Universe::ISystem* const system = Universe::GetSystem(systemID);
                if (system == nullptr)
                    return;
                const unsigned int count = (unsigned int)system->GetObjectCount();
                for (unsigned int index = 0; index < count; ++index)
                {
                    Universe::SystemObject object = {};
                    if (system->GetSystemObject(index, &object) && !OnObject(object))
                        return;
                }
            }

            // false ends the search.
            bool OnObject(const Universe::SystemObject& object)
            {
                bool match = false;
                if (ExactID != NO_OBJECT_ID)
                {
                    match = (WorldObjectID)CreateID(object.Nickname.Data) == ExactID;
                }
                else if (ByNickname)
                {
                    wchar_t nickname[sizeof(object.Nickname.Data)];
                    MultiByteToWideChar(CP_ACP, 0, object.Nickname.Data, -1, nickname,
                                        sizeof(nickname) / sizeof(nickname[0]));
                    for (wchar_t* c = nickname; *c != L'\0'; ++c)
                        *c = (wchar_t)towlower(*c);
                    match = wcsstr(nickname, Text) != nullptr;
                }
                else
                {
                    wchar_t name[128];
                    match = GetResourceText((unsigned int)object.IDsName, name,
                                            sizeof(name) / sizeof(name[0])) &&
                            wcsstr(name, Text) != nullptr;
                }
                if (!match)
                    return true;
                if (Skip != 0)
                {
                    --Skip;
                    return true;
                }
                Found = (WorldObjectID)CreateID(object.Nickname.Data);
                return false;
            }
        };

        // The object a jump word names in the system, or 0 after an error line.
        WorldObjectID FindObject(const wchar_t* args, StarSystemID systemID)
        {
            const WorldObjectID id = (WorldObjectID)NicknameID(args);
            StarSystemID objectSystem = NO_SYSTEM_ID;
            if (pub::SpaceObj::GetSystem(id, objectSystem) == 0 && objectSystem != NO_SYSTEM_ID)
                return id;

            ObjectSearch exact;
            exact.ExactID = id;
            exact.Text = nullptr;
            exact.ByNickname = false;
            exact.Skip = 0;
            exact.Found = NO_OBJECT_ID;
            exact.Search(systemID);
            if (exact.Found != NO_OBJECT_ID)
                return exact.Found;

            wchar_t text[128];
            const bool byNickname = args[0] == L'~';
            wcsncpy_s(text, sizeof(text) / sizeof(text[0]), byNickname ? args + 1 : args, _TRUNCATE);
            ObjectSearch search;
            search.ExactID = NO_OBJECT_ID;
            search.Skip = Console::TakeMatchIndex(text);
            search.ByNickname = byNickname;
            if (byNickname)
            {
                for (wchar_t* c = text; *c != L'\0'; ++c)
                    *c = (wchar_t)towlower(*c);
            }
            search.Text = text;
            search.Found = NO_OBJECT_ID;
            if (text[0] != L'\0')
                search.Search(systemID);
            if (search.Found == NO_OBJECT_ID)
                Print(COLOUR_ERROR, L"Object not found.");
            return search.Found;
        }

        // The place in front of an object: beside a docking ring, before a jump gate or hole
        // facing it, at the end of a trade lane ring, else one radius (planets: one or two)
        // from the object facing it.
        void PlaceAtObject(WorldObjectID ship, WorldObjectID object, Placement& place)
        {
            Vector targetPosition;
            Matrix targetOrientation;
            pub::SpaceObj::GetLocation(object, targetPosition, targetOrientation);
            unsigned int type = 0;
            pub::SpaceObj::GetType(object, type);

            float radius = 0.0f;
            float burnRadius = 0.0f;
            Vector center;
            pub::SpaceObj::GetRadius(object, radius, center);
            pub::SpaceObj::GetBurnRadius(object, burnRadius, center);
            if (burnRadius > radius)
                radius = burnRadius;

            // A mooring point: a station of the docking_fixture archetype, moored to as a ring.
            bool moor = false;
            if ((type & OBJ_STATION) != 0)
            {
                GameArchetypeID archetype = NO_ARCHETYPE_ID;
                pub::SpaceObj::GetSolarArchetypeID(object, archetype);
                moor = archetype == (GameArchetypeID)CreateID("docking_fixture");
            }

            if ((type & OBJ_DOCKING_RING) != 0 || moor)
            {
                place.Position = targetPosition;
                place.Orientation = targetOrientation;
                MoveForward(place.Position, place.Orientation, -radius);
                if (!moor)
                    MoveRight(place.Position, place.Orientation, DOCKING_RING_SIDE_OFFSET);
                return;
            }
            if ((type & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                place.Position = targetPosition;
                place.Orientation = targetOrientation;
                MoveForward(place.Position, place.Orientation, 1.5f * radius);
                TurnAround(place.Orientation);
                return;
            }
            if ((type & OBJ_TRADELANE_RING) != 0)
            {
                // Behind the ring as the lane runs; from that side, the other end of it.
                place.Orientation = targetOrientation;
                Vector behind = targetPosition;
                MoveForward(behind, place.Orientation, -radius);
                if (DistanceSquared(place.Position, behind) >
                    DistanceSquared(place.Position, targetPosition))
                {
                    TurnAround(place.Orientation);
                    place.Position = targetPosition;
                    MoveForward(place.Position, place.Orientation, -radius);
                }
                else
                {
                    place.Position = behind;
                }
                return;
            }

            Vector offset;
            offset.x = place.Position.x - targetPosition.x;
            offset.y = place.Position.y - targetPosition.y;
            offset.z = place.Position.z - targetPosition.z;
            float distance = std::sqrt(DistanceSquared(place.Position, targetPosition));
            if (distance < 1.0f)
            {
                // On the object: come back the way the ship looks.
                offset = Column(place.Orientation, 2);
                distance = 1.0f;
            }
            if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
            {
                // Repeated jumps go between one and two radii.
                if (distance < radius + PLANET_MARGIN || distance > 2.0f * radius + PLANET_MARGIN)
                    radius *= 2.0f;
            }
            place.Position.x = targetPosition.x + offset.x * radius / distance;
            place.Position.y = targetPosition.y + offset.y * radius / distance;
            place.Position.z = targetPosition.z + offset.z * radius / distance;
            Vector look;
            look.x = targetPosition.x - place.Position.x;
            look.y = targetPosition.y - place.Position.y;
            look.z = targetPosition.z - place.Position.z;
            place.Orientation = LookMatrixYup(look);

            if ((type & OBJ_STATION) != 0)
            {
                // A station's arms may reach the place: then the other side, facing back.
                float shipRadius = 0.0f;
                pub::SpaceObj::GetRadius(ship, shipRadius, center);
                Vector probe = place.Position;
                MoveForward(probe, place.Orientation, -shipRadius / 2.0f);
                const float probeRadius = shipRadius / 2.0f - 1.0f;
                bool empty = true;
                pub::SpaceObj::IsPosEmpty(place.SystemID, probe, probeRadius, empty);
                if (!empty)
                {
                    MoveForward(place.Position, place.Orientation, 2.0f * radius);
                    TurnAround(place.Orientation);
                }
            }
        }

        void CommandJump(const wchar_t* args)
        {
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            Placement target = here;

            double values[3];
            bool given[3];
            const bool numbers = *args != L'\0' &&
                                 (iswdigit(*args) || *args == L'-' || *args == L'+' ||
                                  *args == L'.' || *args == L',');
            if (numbers)
            {
                // Forward, right, up.
                const int count = ParseValues(args, values, given, 3);
                if (count < 0)
                    return;
                if (given[0])
                    MoveForward(target.Position, here.Orientation, (float)values[0]);
                if (count > 1 && given[1])
                    MoveRight(target.Position, here.Orientation, (float)values[1]);
                if (count > 2 && given[2])
                    MoveUp(target.Position, here.Orientation, (float)values[2]);
            }
            else
            {
                WorldObjectID object = NO_OBJECT_ID;
                if (*args == L'\0')
                {
                    pub::SpaceObj::GetTarget(ship, object);
                    if (object == NO_OBJECT_ID)
                    {
                        Print(COLOUR_ERROR, L"No target.");
                        return;
                    }
                }
                else
                {
                    object = FindObject(args, here.SystemID);
                    if (object == NO_OBJECT_ID)
                        return;
                }
                StarSystemID objectSystem = NO_SYSTEM_ID;
                pub::SpaceObj::GetSystem(object, objectSystem);
                if (objectSystem == NO_SYSTEM_ID)
                {
                    // Waypoints and other client-only objects are not known to the server.
                    Print(COLOUR_ERROR, L"Object not found.");
                    return;
                }
                if (object == ship)
                {
                    Print(COLOUR_ERROR, L"That is the own ship.");
                    return;
                }
                target.SystemID = objectSystem;
                PlaceAtObject(ship, object, target);
            }
            if (MoveTo(here, target))
                PrintPosition(target.Position);
        }

        // ---- system ----

        // The system a word names: a nickname, "." for the current system, or part of a name
        // (case kept; *, ** or *N for a later match). Null after an error line.
        const Universe::ISystem* FindSystem(const wchar_t* word, StarSystemID currentSystem)
        {
            if (wcscmp(word, L".") == 0)
                return Universe::GetSystem(currentSystem);
            const Universe::ISystem* system = Universe::GetSystem((StarSystemID)NicknameID(word));
            if (system != nullptr)
                return system;
            wchar_t text[128];
            wcsncpy_s(text, sizeof(text) / sizeof(text[0]), word, _TRUNCATE);
            unsigned int skip = Console::TakeMatchIndex(text);
            if (text[0] != L'\0')
            {
                for (const Universe::ISystem* candidate = Universe::GetFirstSystem(); candidate != nullptr;
                     candidate = Universe::GetNextSystem())
                {
                    wchar_t name[128];
                    if (!GetResourceText((unsigned int)candidate->StridName, name,
                                         sizeof(name) / sizeof(name[0])) ||
                        wcsstr(name, text) == nullptr)
                    {
                        continue;
                    }
                    if (skip == 0)
                        return candidate;
                    --skip;
                }
            }
            Print(COLOUR_ERROR, L"System not found.");
            return nullptr;
        }

        void PrintSystem(StarSystemID systemID)
        {
            wchar_t nickname[64];
            SystemNickname(systemID, nickname, sizeof(nickname) / sizeof(nickname[0]));
            Printf(COLOUR_TEXT, L"system = %s", nickname);
        }

        // system [system [object | x, y, z[, pitch, yaw, roll]]]: show the system, or go to a
        // system: to a position, to an object as jump places the ship, or to the ship's current
        // position there.
        void CommandSystem(const wchar_t* args)
        {
            if (*args == L'\0')
            {
                DecompPlayerInfo info = {sizeof(info)};
                if (Server().GetPlayer((unsigned int)Player(), &info) != 0)
                    PrintSystem((StarSystemID)info.SystemID);
                return;
            }
            Placement here;
            WorldObjectID ship = NO_OBJECT_ID;
            if (!CurrentPlace(here, ship))
                return;
            wchar_t word[64];
            TakeWord(args, word, sizeof(word) / sizeof(word[0]));
            const Universe::ISystem* const system = FindSystem(word, here.SystemID);
            if (system == nullptr)
                return;
            Placement target = here;
            target.SystemID = system->NicknameID;

            const bool numbers = *args != L'\0' &&
                                 (iswdigit(*args) || *args == L'-' || *args == L'+' ||
                                  *args == L'.' || *args == L',');
            bool rotation = false;
            if (numbers)
            {
                double values[6];
                bool given[6];
                const int count = ParseValues(args, values, given, 6);
                if (count < 0)
                    return;
                float* const axes[3] = {&target.Position.x, &target.Position.y, &target.Position.z};
                for (int index = 0; index < 3 && index < count; ++index)
                {
                    if (given[index])
                        *axes[index] = (float)values[index];
                }
                rotation = count > 3;
                if (rotation)
                {
                    Vector angles = EulerAngles(here.Orientation);
                    float* const turns[3] = {&angles.x, &angles.y, &angles.z};
                    for (int index = 0; index + 3 < count; ++index)
                    {
                        if (given[index + 3])
                            *turns[index] = (float)values[index + 3];
                    }
                    target.Orientation = EulerMatrix(angles);
                }
            }
            else if (*args != L'\0')
            {
                const WorldObjectID object = FindObject(args, target.SystemID);
                if (object == NO_OBJECT_ID)
                    return;
                StarSystemID objectSystem = NO_SYSTEM_ID;
                pub::SpaceObj::GetSystem(object, objectSystem);
                if (object == ship)
                {
                    Print(COLOUR_ERROR, L"That is the own ship.");
                    return;
                }
                if (objectSystem == target.SystemID)
                {
                    PlaceAtObject(ship, object, target);
                }
                else if (objectSystem != NO_SYSTEM_ID || target.SystemID == here.SystemID)
                {
                    Print(COLOUR_ERROR, L"Object not found.");
                    return;
                }
                else
                {
                    // The server has the object once the ship is in its system: the ship goes
                    // there at its position, and RunPendingMove places it at the object.
                    if (!MoveTo(here, target))
                        return;
                    PrintSystem(target.SystemID);
                    s_PendingJump.Player = Player();
                    s_PendingJump.SystemID = target.SystemID;
                    s_PendingJump.ObjectID = object;
                    s_PendingJump.StartTicks = GetTickCount64();
                    return;
                }
            }
            if (!MoveTo(here, target))
                return;
            PrintSystem(target.SystemID);
            PrintPosition(target.Position);
            if (rotation)
                PrintRotation(target.Orientation);
        }

        // ---- base ----

        void BaseName(const Universe::IBase* base, wchar_t* out, size_t capacity)
        {
            if (!GetResourceText((unsigned int)base->StridName, out, capacity))
                MultiByteToWideChar(CP_ACP, 0, base->Nickname.Value, -1, out, (int)capacity);
        }

        void PrintBase(const Universe::IBase* base)
        {
            wchar_t name[128];
            BaseName(base, name, sizeof(name) / sizeof(name[0]));
            wchar_t nickname[64];
            MultiByteToWideChar(CP_ACP, 0, base->Nickname.Value, -1, nickname,
                                sizeof(nickname) / sizeof(nickname[0]));
            Printf(COLOUR_TEXT, L"%s (%s)", name, nickname);
        }

        // The base a word names: a nickname, "." for the last base, or part of a name (case
        // kept; *, ** or *N for a later match). Null after an error line.
        Universe::IBase* FindBase(const wchar_t* args, UniverseBaseID lastBase)
        {
            if (wcscmp(args, L".") == 0)
                return Universe::GetBase(lastBase);
            Universe::IBase* base = Universe::GetBase((UniverseBaseID)NicknameID(args));
            if (base != nullptr)
                return base;
            wchar_t text[128];
            wcsncpy_s(text, sizeof(text) / sizeof(text[0]), args, _TRUNCATE);
            unsigned int skip = Console::TakeMatchIndex(text);
            if (text[0] != L'\0')
            {
                for (base = Universe::GetFirstBase(); base != nullptr; base = Universe::GetNextBase())
                {
                    // The intro scenes' bases are not places to land.
                    if (_strnicmp(base->Nickname.Value, "intro", 5) == 0)
                        continue;
                    wchar_t name[128];
                    BaseName(base, name, sizeof(name) / sizeof(name[0]));
                    if (wcsstr(name, text) == nullptr)
                        continue;
                    if (skip == 0)
                        return base;
                    --skip;
                }
            }
            Print(COLOUR_ERROR, L"Base not found.");
            return nullptr;
        }

        void CommandBase(const wchar_t* args)
        {
            DecompPlayerInfo info = {sizeof(info)};
            if (Server().GetPlayer((unsigned int)Player(), &info) == 0)
                return;
            const UniverseBaseID lastBase = g_Players[Player()].LastBaseID;
            if (*args == L'\0')
            {
                const Universe::IBase* const base =
                    Universe::GetBase(info.BaseID != 0 ? (UniverseBaseID)info.BaseID : lastBase);
                if (base == nullptr)
                    Print(COLOUR_ERROR, L"Base not found.");
                else
                    PrintBase(base);
                return;
            }
            if (info.BaseID != 0)
            {
                // Docked: only the client can leave the base without a launch. The single player
                // server runs in the game's process, where the client part exports this.
                const Universe::IBase* const target = FindBase(args, lastBase);
                if (target == nullptr || target->NicknameID == (UniverseBaseID)info.BaseID)
                    return;
                typedef int(__cdecl * EnterBaseFn)(unsigned int);
                const HMODULE client = GetModuleHandleA("console_client.dll");
                const EnterBaseFn enterBase =
                    client != nullptr ? reinterpret_cast<EnterBaseFn>(
                                            GetProcAddress(client, "ConsoleClientEnterBase"))
                                      : nullptr;
                wchar_t name[128];
                BaseName(target, name, sizeof(name) / sizeof(name[0]));
                if (enterBase == nullptr || enterBase((unsigned int)target->NicknameID) == 0)
                    Printf(COLOUR_ERROR, L"Cannot go to %s now.", name);
                else
                    Printf(COLOUR_TEXT, L"Going to %s.", name);
                return;
            }
            if (info.ShipID == 0)
            {
                Print(COLOUR_ERROR, L"Not in space.");
                return;
            }
            const Universe::IBase* const base = FindBase(args, lastBase);
            if (base == nullptr)
                return;
            PrintBase(base);
            pub::Player::ForceLand(Player(), base->NicknameID);
        }

        struct Handler
        {
            const wchar_t* Name;
            CommandFn Run;
        };

        const Handler HANDLERS[] = {
            {L"base", CommandBase},
            {L"jump", CommandJump},
            {L"pos", CommandPos},
            {L"posr", CommandPosRelative},
            {L"rot", CommandRot},
            {L"rotr", CommandRotRelative},
            {L"system", CommandSystem},
        };
    } // namespace

    CommandFn FindMoveHandler(const wchar_t* name)
    {
        for (const Handler& handler : HANDLERS)
        {
            if (wcscmp(handler.Name, name) == 0)
                return handler.Run;
        }
        return nullptr;
    }

    void ResetMoveSession()
    {
        for (Bookmark& mark : s_Bookmarks)
            mark.Set = false;
        s_PendingJump.Player = NO_CLIENT_ID;
    }

    GameClientID PendingMovePlayer()
    {
        return s_PendingJump.Player;
    }

    void RunPendingMove()
    {
        const PendingJump jump = s_PendingJump;
        DecompPlayerInfo info = {sizeof(info)};
        if (Server().GetPlayer((unsigned int)jump.Player, &info) == 0)
        {
            s_PendingJump.Player = NO_CLIENT_ID;
            return;
        }
        if (info.BaseID != 0 || GetTickCount64() - jump.StartTicks > PENDING_JUMP_TIMEOUT_MS)
        {
            s_PendingJump.Player = NO_CLIENT_ID;
            Print(COLOUR_ERROR, L"The ship did not arrive; the move to the object is cancelled.");
            return;
        }
        if ((StarSystemID)info.SystemID != jump.SystemID || info.ShipID == 0)
            return;
        s_PendingJump.Player = NO_CLIENT_ID;

        Placement here;
        WorldObjectID ship = NO_OBJECT_ID;
        if (!CurrentPlace(here, ship))
            return;
        StarSystemID objectSystem = NO_SYSTEM_ID;
        pub::SpaceObj::GetSystem(jump.ObjectID, objectSystem);
        if (objectSystem != jump.SystemID)
        {
            Print(COLOUR_ERROR, L"Object not found.");
            return;
        }
        Placement target = here;
        PlaceAtObject(ship, jump.ObjectID, target);
        if (MoveShip(target))
            PrintPosition(target.Position);
    }
} // namespace ConsoleServer
