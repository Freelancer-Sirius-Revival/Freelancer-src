// The missions that bar characters and mission vendors offer.
//
// Retail: Content.dll.

#pragma once

struct BaseNpcMission;
struct BarMissionOfferData;
struct CContentPlayerState;

// A random mission for the player from a base and a reputation group. False when none was
// found; out can hold a loader even then, which the caller releases.
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out);

struct BaseVisit;
struct CContentBase;

// Fills visit->VendorOffers with missions of the base's factions that are not hostile to the
// player. An empty vendor tells the player the reason.
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state);
void __cdecl ClearMissionVendorOffers(BaseVisit* visit);
