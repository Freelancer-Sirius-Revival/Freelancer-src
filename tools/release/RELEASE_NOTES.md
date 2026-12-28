# Freelancer Decomp 1.3

Changes since 1.2

## Highlights

- **Story missions.** Eleven bugs of the original are fixed. Most of them stopped a mission or let it fail without a
  mistake of the player:
  - When the game was closed while a story mission was offered, the story did not go on from the automatic save. The offer now comes
    again.
  - Missions 3, 6 and 7 could get stuck: after the fights at the third buoy and the research station, after a second false start of the
    race, and at the fleet battle.
  - Missions 2, 9 and 10 could fail when Ashcroft's escorts died early, when a patrol came near the arch, and when the time at a jump
    hole ran out during the jump.
  - Mission 13: King could die at the Osiris without a message.
- **Cutscenes on wide screens** show the same part of the scene as on 4:3, as large as possible. In 1.0 to 1.2 people waited or appeared
  at the sides, and the news overlay of the first scene ended before the edges. Screens wider than 1.85:1 get bars at the left and right.
  `[Cinematics] original_picture = false` shows more at both sides again, `letterbox_aspect = 1.333` the whole 4:3 picture.
- **Rooms on wide screens.** In 24 room views the walls, the ground or the sky ended inside the picture, for example with a black corner
  on the deck of six Bretonia bases. In 15 bars a wall at the left edge was cut open. Both were in 1.0 to 1.2.
- **About 115 more bugs of the original fixed.** The most noticeable ones:
  - A radio message in combat ended a less important one and was then dropped itself.
  - The game played at most 24 sounds at the same time, whatever Options said. The limit is now 128.
  - Jettison and Trade Routes used another item than the selected one when a part of the ship was hit while the inventory was open.
  - Holes in surfaces with two sides, for example in the struts of shipyards and damaged stations, had black edges on the back.
  - Options: Esc at the question about a new resolution kept that resolution, and no answer also undid all other changes of the page.
    In the key map, CLEAR could move a key from one command to another.
  - The nav map named the wrong sector for a waypoint in another system, and the map in the mission briefing ran at double speed.
  - With waypoints in several systems, a reached waypoint deleted the later ones.
  - The red damage arrows were turned: a hit from the right could light up the upper one.
  - A random mission could still fail in the 5 seconds between the last goal and the reward, for example when the player docked.
  - Mission ships that have to wait for the player flew on for up to 270 m first.
  - After loading a game saved in space, a mission formation with a new leader followed an old order.
  - A click on the arrow of a list scrolled further at a higher frame rate.
  - Dealers: a click could select another item than the one under the cursor.
  - A double click on the icon in the title bar closed the game without a question.
- **Bugs of the decomp itself.** The original does not have them. In brackets the releases with the bug:
  - Dealers showed a much too high speed for missiles, torpedoes and disruptors (1.0 to 1.2).
  - The keys for the next and previous enemy did nothing in about half of the presses (1.0 to 1.2).
  - NPCs that were neutral towards the attacker of a friend stayed out of the fight (1.0 to 1.2).
  - Docked traders and wingmen flew on without a launch (1.0 to 1.2).
  - The ships that guide the player in missions 2, 6, 8 and 10 turned back to a point behind them (1.0 to 1.2).
  - FLServer sent some characters of the message of the day damaged (1.0 to 1.2).
  - The leader of a group could not open the formation list in multiplayer (1.1, 1.2).
  - The server log had lines about `teleport` and `speed` for honest players at each gate jump (1.1, 1.2).
  - `exclusion_spheres = false` had no effect on arrivals and launches (1.1, 1.2).
  - No traffic came out of a trade lane beside the player (1.2).
  - The last 12 commands of the key map in Options could not be reached (1.2).
- **Reference on the website.** A new section lists all 3,826 types of the source code, and the sections and keys of 83 data files with type, default and effect. Both have a search.
  Five guides show a first mod step by step: a gun, a ship, NPC patrols, a system and a base.
- **Clearer explanations.** The texts of all settings in `decomp_extended.ini` and of the keys in the INI reference are easier to read, and wrong ones are corrected.

## Multiplayer

- **Modified clients.** The server now refuses more of what a modified client can send: taking goods from the other player in a trade,
  duplicating guns, selling one item and handing over another, entering a base without docking, making the ship invincible, carrying more
  than the hold allows, and messages that crash the server or use up its memory.
- Players who entered a system later saw destroyed wrecks and weapons platforms, and the server forgot the damage of stations that a
  player could not see. Now all players see the same.
- The protection after a launch or a jump lasts until the player's own client is ready.
- During a jump, other players saw the ship at a wrong place for a moment.
- When a player joins or leaves a faction, the players near the ship are always told.
- An invitation into a group ends when the invited player leaves. The next player could join with it.
- The server list shows the servers of the last logins first.
- FLServer: a character that is deleted while its player is online no longer comes back. Two parts that wrote to the log at the same
  moment could freeze the server. When FLServer cannot read a message of a player and disconnects them, the log names both. The window for
  the server news takes only as much text as is saved and sent, 2,559 characters.

## For mod makers

- **Mistakes in mods have a line in the log,** with file, line and nickname: sections and keys that the game does not know, missing models,
  system files and rooms, and unknown names of fuses, hardpoint types, pilots, factions, goods and rooms.
  `[Log] warn_unknown_ini_names = false` turns off the lines for unknown sections and keys.
- **Crashes fixed:** a missing ship model, a wrong `goto` of a jump gate, a base without a dock, an unknown `cruise_disrupt_effect`, long
  names of factions and pilots, long tool tips and names of saves, damaged model and material files, and zeros in `AppGUID`.
- A character on a base that no longer exists starts at its last base, not at the centre of the system.
- Stations and goods with `hit_pts = 0` count as undamaged.
- The leader of a patrol scans cargo again after it has docked and launched.
- Goods whose nickname differs from that of their equipment work with NPCs, sounds and FLHook.
- The material types `WireMaterial` and `ShadowMaterial`, texture animations with a negative `FPS` and wave files above 65,535 Hz work.
- `luaprofile.dll` is no longer part of the decomp. The game never loaded it.
- Plugins have to be built again: the variables of `constants.ini` in `Common.dll` are now fields of six structs, for example
  `g_GameConsts.LootUnseenRadius`.

`docs/retail_bugs_fixed.md` lists all fixed bugs of the original.

## For developers

| Source code without third-party libraries | 1.2 | 1.3 |
|---|---|---|
| Lines | 515,000 | 493,000 |
| of these code, without comments and empty lines | 411,000 | 391,000 |
| Lines of third-party libraries without FLHook | 106,000 | 63,000 |
| Functions with more than 100 lines | 162 | 59 |
| Functions with five or more levels of nesting | 35 | 1 |
| Text copies without a limit | 428 | 2 |
| Variables shared between source files | 363 | 92 |
| Places with `delete` | 219 | 102 |
| Source files with more than 2,000 lines | 15 | 4 |

All of the source code was read once more for this version. Three examples:

IDs have their own types, for example for ships, bases, goods, factions and players. Mixing two kinds is a compile error:

```cpp
// 1.2
virtual void ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID) = 0;
// 1.3
virtual void ReqAddItem(GameArchetypeID archID, const char* hardpoint, int count, float health, bool mounted, GameClientID sessionID) = 0;
```

Long functions are lists of named steps. A part of the options window, whose `Update` went from 132 lines to 36:

```cpp
// 1.2
if (m_Anim < 1.0 && !m_InGame)
{
    if (!m_ClosingAnim)
    {
        m_Anim += dt * SLIDE_SPEED;
        SlidePageColumn(buttons, texts, m_Anim);
        if (m_Anim > 0.0)
        {
            if (m_CurPage == PREF_PAGE_KEY_MAP)
            // ... 50 more lines
// 1.3
if (!m_InGame && m_ClosingAnim)
{
    dt = std::min<double>(dt, MAX_FLIP_STEP_SECONDS);
    SlideClosed(dt);
    if (m_Closed)
        return;
}
else if (!m_InGame && m_Anim < 1.0)
{
    SlideOpen(dt);
}
```

Functions return values and do not fill buffers of the caller. The parser for the page files of the menus:

```cpp
// 1.2
UIWidgetEntry* UIPageDesc::ParseBoundsLine(char const* line, char const* type, char const* name)
{
    float left = 0.0f;
    // ... top, right, bottom
    int count = sscanf(line, "%s %s %f %f %f %f", type, name, &left, &top, &right, &bottom);
    if (count != 6)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadBounds* payload = static_cast<UIPayloadBounds*>(TrackedNew(sizeof(UIPayloadBounds)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    return entry;
}
// 1.3
bool ParseBoundsLine(char const* line, UIWidgetEntry& entry)
{
    UIPayloadBounds payload = {};
    int const count = sscanf(line, "%*s %*s %f %f %f %f", &entry.Left, &entry.Top,
                             &payload.Right, &payload.Bottom);
    entry.Payload = payload;
    return count == 4;
}
```

- A `std::unique_ptr` or a container deletes most objects, members have their initial value in the class, and copies of texts have a limit.
- Code that existed several times is one function, and large source files are split by topic.
- About 47,000 lines of unused code are gone: qhull with the part of the physics library that builds hulls, MiniZip, `luaprofile.dll`,
  the RegExp component of DACOM, dialogs that nothing opened and support for input methods from before Windows Vista.
- The test harness plays the original story missions, operates the menus and lets an original client play on the new server. It has 460
  scenarios, 1.2 had 214. They run 76 % of the functions, which are 84 % of the code.
- New guides: economy and dealers, flight HUD, interface, saves and character files, sound and voice.
