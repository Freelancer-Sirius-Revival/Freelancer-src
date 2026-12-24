// The server's tests of what a multiplayer client reports. See AntiCheat.h.

#include "AntiCheat.h"
#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Server/IServerTypes.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include "Common/DecompExtended.h"
#include "Common/ResaleFractions.h"
#include "Common/StringCache.h"
#include "Common/Constants.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/AsteroidSystem.h"
#include "Common/Reputation.h"
#include "Common/FmtStr.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/Simple.h"
#include "Common/EqObj.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/EquipmentArchetype.h"
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
    constexpr double DEFAULT_MARGIN_PERCENT = 100.0;
    constexpr float DEFAULT_MINING_REPORT_DISTANCE = 2000.0f;
    constexpr double NO_PAYMENT_TIME = -1.0e9;
    constexpr int REPORT_HIT_INTERVAL = 100;
    constexpr float REPAIR_HEALTH_TOLERANCE = 0.001f;
    constexpr int MAX_REPORTED_ITEM_CHARS = 400;
    constexpr double RATE_GRACE_SECONDS = 1.0;

    // [AntiCheat] log_measured: measured values are logged.
    bool s_LogMeasured = true;
    // In percent above the value of the server.
    double s_HitRateMargin = DEFAULT_MARGIN_PERCENT;
    double s_HitRangeMargin = DEFAULT_MARGIN_PERCENT;
    double s_MiningRateMargin = DEFAULT_MARGIN_PERCENT;
    double s_SpeedMargin = DEFAULT_MARGIN_PERCENT;
    double s_TeleportMargin = DEFAULT_MARGIN_PERCENT;
    double s_TradeDistanceMargin = DEFAULT_MARGIN_PERCENT;
    // [AntiCheat] mining_report_distance: from the ship and from the loot zone.
    float s_MiningReportDistance = DEFAULT_MINING_REPORT_DISTANCE;

    const DecompExtended::Key ANTI_CHEAT_KEYS[] = {
        DecompExtended::Bool("AntiCheat", "log_measured", &s_LogMeasured, true,
                           DecompExtended::SIDE_SERVER,
                           "Log reports that exceed the server's tolerance for hit "
                           "rate, hit range, mining rate, speed, position changes or "
                           "trade distance. The server still accepts these reports."),
        DecompExtended::Double("AntiCheat", "hit_rate_margin", &s_HitRateMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Percentage by which reported hits may exceed the number of shots the "
                             "ship can fire in ten seconds before the server logs the discrepancy.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "hit_range_margin", &s_HitRangeMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Tolerance of two checks of a reported hit: the distance from the "
                             "shooting ship to the hit object against the range of the gun, and "
                             "the distance from the impact point to the hit object against its "
                             "radius. The server allows another 100 m for lag before it logs the "
                             "hit.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "mining_rate_margin", &s_MiningRateMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Percentage by which mining reports may exceed the number of shots the "
                             "ship can fire in ten seconds before the server logs the discrepancy.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "speed_margin", &s_SpeedMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Tolerance above cruise speed for the average speed of a ship over "
                             "two seconds. The server skips trade lanes and the first few seconds "
                             "after a launch, jump or lane exit.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "teleport_margin", &s_TeleportMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Tolerance for movement between position reports. The "
                             "server compares the distance with cruise speed times "
                             "elapsed time and allows an extra 50 m before logging.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "trade_distance_margin", &s_TradeDistanceMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Tolerance above 1500 m when a trade "
                             "completes. The server logs larger "
                             "distances and assumes the client uses "
                             "the default [Trade] max_distance.")
            .AtLeast(0.0),
        DecompExtended::Float("AntiCheat", "mining_report_distance", &s_MiningReportDistance,
                            DEFAULT_MINING_REPORT_DISTANCE, DecompExtended::SIDE_SERVER, "m",
                            "Maximum distance from the reported asteroid to the ship and from the "
                            "asteroid to its loot zone. The server ignores reports beyond this limit.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_AntiCheatKeysRegistration(ANTI_CHEAT_KEYS);

    // Hits and mining reports are counted over this time, in seconds.
    const double RATE_WINDOW = 10.0;
    // For this time after a change of system, base or ship, reports about the old one are not
    // logged. In seconds.
    const double LOCATION_GRACE = 10.0;
    // For this time after a launch, a jump or a trade lane the motion is not measured. In
    // seconds.
    const double MOTION_QUIET = 10.0;
    // The average speed is measured over this time, in seconds.
    const double SPEED_WINDOW = 2.0;
    // Reports kept for the speed, and the least time between two of them in seconds of the
    // client.
    const size_t MAX_MOTION_SAMPLES = 64;
    const double MIN_SAMPLE_STEP = 0.05;
    // A position may be this far beyond cruise speed times the elapsed time.
    const double TELEPORT_SLACK = 50.0;
    // A hit may be this far beyond the range of the gun and the radius of the object, because of
    // the delay of the network.
    const double RANGE_SLACK = 100.0;
    // The default of [Trade] max_distance.
    const double TRADE_DISTANCE = 1500.0;
    // A repair needs a cash request within this time before it, in seconds.
    const double REPAIR_PAYMENT_WINDOW = 5.0;
    // The default of [Market] max_good_price of the client.
    const float CLIENT_MAX_GOOD_PRICE = 9999999.0f;
    // The client adds it to the price of used equipment before it cuts the fraction.
    const double USED_PRICE_ROUNDING = 0.4999989867210388;
    // Limits of a valid orientation.
    const double MIN_QUATERNION_LENGTH_SQ = 0.81;
    const double MAX_QUATERNION_LENGTH_SQ = 1.21;
    // Ammo bought within this time after the payment of a package belongs to it, in seconds.
    const double AMMO_PURCHASE_WINDOW = 2.0;
    // Seconds after a refused purchase within which its cash request and its package's ammo are
    // refused too. The client sends them all at once.
    const double REFUSED_PURCHASE_WINDOW = 2.0;
    // Lines per second and session; one line gives the number of the others.
    const unsigned int LINES_PER_SECOND = 5;

    // A purchase whose cash request is still to come.
    struct PendingBuy
    {
        bool Active = false;
        // The server can compute the price: a good for sale at the player's base, no ship.
        bool Contained = false;
        // The good comes with ammo.
        bool Package = false;
        unsigned int BaseID = 0;
        unsigned int GoodID = 0;
        unsigned int Count = 0;
    };

    // A purchase refused for the player's reputation: the requests that belong to it are refused
    // as well.
    struct RefusedBuy
    {
        double At = -1.0e9;
        // The item, and the ammo of its package.
        unsigned int ArchID = 0;
        unsigned int AmmoArchID = 0;
        // The cash request has not arrived yet.
        bool CashDue = false;
        // A ship package: the requests of the new ship follow, the hull status last.
        bool Ship = false;
    };

    // Ammo that comes with a launcher. The client buys it after the payment of the launcher and
    // then adds it; it is charged when it is added.
    struct PendingAmmo
    {
        bool Active = false;
        // The purchase has arrived.
        bool Bought = false;
        // When the launcher was paid.
        double PaidAt = 0.0;
        unsigned int ArchID = 0;
        unsigned int GoodID = 0;
        unsigned int BaseID = 0;
        int MaxCount = 0;
    };

    // A sale. The client sends the cash request, then GFGoodSell, then the removal of the item.
    // The money is held until the removal.
    struct PendingSale
    {
        bool Active = false;
        int Claim = 0;
        bool Sold = false;
        unsigned int BaseID = 0;
        unsigned int GoodID = 0;
        unsigned int Count = 0;
    };

    struct MotionSample
    {
        double Time;
        Vector Position;
    };

    struct SessionState
    {
        // By the name of the test.
        std::map<std::string, unsigned int> Hits;
        // The line limit: the current second, its lines and those that were left out.
        long long LineSecond = -1;
        unsigned int LinesInSecond = 0;
        unsigned int Suppressed = 0;

        // The current and the previous place and ship, with the time of the change.
        unsigned int KnownSystemID = 0;
        unsigned int KnownBaseID = 0;
        unsigned int PreviousSystemID = 0;
        double LocationChangedAt = 0.0;
        unsigned int KnownShipID = 0;
        unsigned int PreviousShipID = 0;
        double ShipChangedAt = 0.0;

        // What the launchers of the ship can fire, also those lost since the launch.
        std::set<unsigned int> Munitions;
        // Times of the server: hits by the own ship and mining reports.
        std::deque<double> HitTimes;
        std::deque<double> MiningTimes;

        // Positions with the time of the client, and when the measure starts again.
        std::deque<MotionSample> Motion;
        bool InLane = false;
        double MotionQuietUntil = 0.0;
        // The ship was moved by an admin and its new position is still to come.
        bool TeleportPending = false;
        Vector TeleportTarget = {0.0f, 0.0f, 0.0f};
        double TeleportAt = 0.0;

        PendingBuy Buy;
        RefusedBuy Refused;
        // The ammo of the package last bought and when: the client buys it with the launcher,
        // whatever reputation the ammo alone requires.
        unsigned int PackageAmmoArchID = 0;
        double PackageBoughtAt = -1.0e9;
        PendingAmmo Ammo;
        PendingSale Sale;
        // The last cash request on a base.
        double LastPaymentAt = NO_PAYMENT_TIME;
        // The ship packages bought since the landing, with their number.
        std::map<unsigned int, unsigned int> VisitPackages;
    };

    std::map<unsigned int, SessionState> s_Sessions;

    double Now()
    {
        return g_ElapsedTimeAccum;
    }

    // Only printable ASCII, so that a name cannot forge a line of the log.
    std::string Narrow(const wchar_t* text)
    {
        std::string out;
        while (text != nullptr && *text != L'\0')
        {
            const wchar_t ch = *text;
            out.append(1, (ch >= L' ' && ch <= L'~') ? (char)ch : '?');
            ++text;
        }
        return out;
    }

    void PlayerNames(const PlayerData& player, std::string& character, std::string& account)
    {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* resolved = nullptr;
        const int vibe = player.RepVibe;
        if (::Reputation::Vibe::GetName(vibe, nameA, nameB, resolved) != VIBE_RESULT_NOT_FOUND && resolved != nullptr)
            character = Narrow(resolved);
        else
            character = ">>>BAD   NAME<<<";
        account = Narrow(player.AccountName);
    }

    void PrintLine(unsigned int sessionID, const char* check, const char* text)
    {
        std::string character = "?";
        std::string account = "?";
        if (g_Players.IsValid(sessionID))
            PlayerNames(g_Players[sessionID], character, account);
        g_Fdump(FDUMP_ERROR, "LOG: anticheat %s by %s (%s) client %u: %s", check, character.c_str(),
                account.c_str(), sessionID, text);
    }

    // Starts a new second and writes how many lines the last one has left out.
    void StartLineSecond(SessionState& state, unsigned int sessionID)
    {
        const long long second = (long long)std::floor(Now());
        if (second == state.LineSecond)
            return;
        state.LineSecond = second;
        state.LinesInSecond = 0;
        if (state.Suppressed == 0)
            return;
        char text[64];
        snprintf(text, sizeof(text), "%u lines suppressed", state.Suppressed);
        state.Suppressed = 0;
        ++state.LinesInSecond;
        PrintLine(sessionID, "log_limit", text);
    }

    // Writes the line unless LINES_PER_SECOND is reached.
    void WriteLine(unsigned int sessionID, const char* check, const char* text)
    {
        SessionState& state = s_Sessions[sessionID];
        StartLineSecond(state, sessionID);
        if (state.LinesInSecond >= LINES_PER_SECOND)
        {
            ++state.Suppressed;
            return;
        }
        ++state.LinesInSecond;
        PrintLine(sessionID, check, text);
    }

    // Writes the first hit of a test and then every 100th.
    void Report(const char* kind, unsigned int sessionID, const char* check, const char* format,
                va_list args)
    {
        SessionState& state = s_Sessions[sessionID];
        StartLineSecond(state, sessionID);
        const unsigned int hit = ++state.Hits[check];
        if (hit % REPORT_HIT_INTERVAL != 1)
            return;
        char detail[256];
        vsnprintf(detail, sizeof(detail), format, args);
        char text[320];
        snprintf(text, sizeof(text), "%s, hit %u: %s", kind, hit, detail);
        WriteLine(sessionID, check, text);
    }

    // For reports that a client without changes cannot send.
    void ReportImpossible(unsigned int sessionID, const char* check, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        Report("impossible", sessionID, check, format, args);
        va_end(args);
    }

    // For values above those of the server. The report is accepted.
    void ReportMeasured(unsigned int sessionID, const char* check, const char* format, ...)
    {
        if (!s_LogMeasured)
            return;
        va_list args;
        va_start(args, format);
        Report("measured", sessionID, check, format, args);
        va_end(args);
    }

    // For reports that are accepted and only logged.
    void ReportObserved(unsigned int sessionID, const char* check, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        Report("observed", sessionID, check, format, args);
        va_end(args);
    }

    // Whether the player has been in the same place for LOCATION_GRACE seconds.
    bool LocationSettled(SessionState& state, const PlayerData& player)
    {
        const double now = Now();
        if (state.KnownSystemID != player.SystemID || state.KnownBaseID != player.CurrentBase)
        {
            state.PreviousSystemID = state.KnownSystemID;
            state.KnownSystemID = player.SystemID;
            state.KnownBaseID = player.CurrentBase;
            state.LocationChangedAt = now;
        }
        return now - state.LocationChangedAt >= LOCATION_GRACE;
    }

    // Whether shipID is the player's ship or was it until a few seconds ago.
    bool IsRecentShip(SessionState& state, const PlayerData& player, unsigned int shipID)
    {
        if (state.KnownShipID != player.ShipObjectID)
        {
            state.PreviousShipID = state.KnownShipID;
            state.KnownShipID = player.ShipObjectID;
            state.ShipChangedAt = Now();
        }
        if (shipID == player.ShipObjectID)
            return true;
        return shipID == state.PreviousShipID && Now() - state.ShipChangedAt < LOCATION_GRACE;
    }

    // An object that is no CSimple belongs to the sender, as in the client.
    unsigned int OwnerOf(const CSrvGameObject* obj, unsigned int sessionID)
    {
        const CSimple* const simple = obj->Csimple();
        return simple != nullptr ? simple->GetOwnerPlayer() : sessionID;
    }

    double Distance(const Vector& a, const Vector& b)
    {
        const double dx = (double)a.x - (double)b.x;
        const double dy = (double)a.y - (double)b.y;
        const double dz = (double)a.z - (double)b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    bool IsFinite(const Vector& v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

    // A station can have no radius for display on the server. The physical bounds include
    // attached parts, and their centre can differ from the position.
    double HitObjectRadius(const CObject& object, Vector& center)
    {
        if (object.BodyPtr != nullptr)
        {
            const float radius = object.GetPhysicalRadiusR(center);
            if (radius > 0.0f && std::isfinite(radius) && IsFinite(center))
                return radius;
        }

        center = object.GetPosition();
        const float radius = object.GetRadius();
        return radius > 0.0f && std::isfinite(radius) ? radius : 0.0;
    }

    // Adds the munitions of all launchers, also destroyed ones, and returns their shots per
    // second.
    double ScanLaunchers(const CSrvGameObject* obj, std::set<unsigned int>& munitions)
    {
        const CEqObj* const eqobj = obj->Ceqobj();
        if (eqobj == nullptr)
            return 0.0;
        double rate = 0.0;
        const EquipManager& equipment = eqobj->GetEquipManager();
        EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
        while (const CEquip* equip = equipment.Traverse(walk))
        {
            const CELauncher* const launcher = CELauncher::Cast(equip);
            if (launcher == nullptr)
                continue;
            const Archetype::CProjectileArchetype* const projectile = launcher->ProjectileArch();
            if (projectile != nullptr)
                munitions.insert(projectile->GetID());
            const Archetype::CLauncherArchetype* const arch = launcher->LauncherArch();
            if (arch != nullptr && arch->RefireDelay > 0.0f)
                rate += (double)launcher->GetProjectilesPerFire() / (double)arch->RefireDelay;
        }
        return rate;
    }

    // The longest range of the guns that fire the munition, 0 for none.
    double GunRange(const CSrvGameObject* obj, unsigned int munitionID)
    {
        const CEqObj* const eqobj = obj->Ceqobj();
        if (eqobj == nullptr)
            return 0.0;
        double range = 0.0;
        const EquipManager& equipment = eqobj->GetEquipManager();
        EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
        while (const CEquip* equip = equipment.Traverse(walk))
        {
            const CEGun* const gun = CEGun::Cast(equip);
            if (gun == nullptr)
                continue;
            const Archetype::CProjectileArchetype* const projectile = gun->ProjectileArch();
            if (projectile == nullptr || projectile->GetID() != munitionID)
                continue;
            const double gunRange = (double)gun->GetMunitionRange();
            if (gunRange > range)
                range = gunRange;
        }
        return range;
    }

    // Logs more reports within RATE_WINDOW than perSecond allows.
    void MeasureRate(std::deque<double>& times, double perSecond, double margin, unsigned int sessionID,
                     const char* check)
    {
        const double now = Now();
        times.push_back(now);
        while (now - times.front() > RATE_WINDOW)
            times.pop_front();
        if (perSecond <= 0.0)
            return;
        // One second more, for reports that arrive together.
        const double allowed = (RATE_WINDOW + RATE_GRACE_SECONDS) * perSecond * (1.0 + margin / 100.0);
        if ((double)times.size() > allowed)
            ReportMeasured(sessionID, check, "%u reports in %.0f s, %.1f allowed", (unsigned int)times.size(),
                           RATE_WINDOW, allowed);
    }

    // The price that the client charges, if the server can compute it: the base must not have a
    // price variance.
    bool ContainedUnitPrice(const PlayerData& player, unsigned int baseID, unsigned int goodID, int& price)
    {
        if (baseID == 0 || baseID != player.CurrentBase)
            return false;
        if (GoodList::FindByID(goodID) == nullptr)
            return false;
        const BaseEntry* const entry = GetBaseDB()->FindBase(baseID);
        if (entry == nullptr || entry->Data == nullptr)
            return false;
        if (entry->Data->GetPriceVariance() != 0.0f)
            return false;
        float value = 0.0f;
        if (pub::Market::GetPrice(baseID, goodID, value) != 0)
            return false;
        if (value < 0.0f || value > CLIENT_MAX_GOOD_PRICE)
            return false;
        price = (int)value;
        return true;
    }

    // 0 without a price.
    double ArchPrice(unsigned int baseID, unsigned int archID)
    {
        const CGoodInfo* const good = GoodList::FindByArchetype(archID);
        if (good == nullptr)
            return 0.0;
        float value = 0.0f;
        if (pub::Market::GetPrice(baseID, good->ID, value) != 0 || value <= 0.0f)
            return 0.0;
        return (double)value;
    }

    // The most that the purchase of a ship can add to the cash: the full value of the old ship,
    // its equipment and the equipment of the new one, which the dealer can keep. A variance of
    // the prices at the base is added.
    double ShipTradeBound(const PlayerData& player, const CGoodInfo& package)
    {
        const unsigned int baseID = player.CurrentBase;
        const double shipFraction = Resale::g_ShipFraction > 1.0f ? (double)Resale::g_ShipFraction : 1.0;
        const double usedFraction =
            Resale::g_UsedEquipmentFraction > 1.0f ? (double)Resale::g_UsedEquipmentFraction : 1.0;
        double priceScale = 1.0;
        const BaseEntry* const entry = GetBaseDB()->FindBase(baseID);
        if (entry != nullptr && entry->Data != nullptr)
            priceScale += std::fabs((double)entry->Data->GetPriceVariance());
        double bound = 0.0;

        const CGoodInfo* const hull = GoodListGet()->FindByShipArch(player.GetShipArchetype());
        float hullPrice = 0.0f;
        if (hull != nullptr && pub::Market::GetPrice(baseID, hull->ID, hullPrice) == 0 && hullPrice > 0.0f)
            bound += (double)hullPrice * priceScale * shipFraction + 1.0;

        for (const EquipDesc& item : player.Equipment)
            bound += (ArchPrice(baseID, item.ArchID) * priceScale * usedFraction + 1.0) * (double)item.Count;
        for (const EquipDesc& item : package.AddonLow)
            bound += (ArchPrice(baseID, item.ArchID) * priceScale + 1.0) * (double)item.Count;
        return bound;
    }

    // What a sale pays. A stackable item gets its full price. For any other item the server does
    // not know whether the client counts it as used, so it pays the claim, up to the higher of
    // the two prices. When the removed item does not fit the sale, or the price is unknown, it
    // logs that and pays the claim.
    int SaleAmount(const PlayerData& player, const PendingSale& sale, unsigned short equipID, int count,
                   unsigned int sessionID)
    {
        const EquipDesc* const item = player.Equipment.FindEquipmentItem(equipID);
        if (item == nullptr || count <= 0 || sale.BaseID != player.CurrentBase ||
            Arch2Good(item->ArchID) != sale.GoodID || (unsigned int)count != sale.Count)
        {
            ReportObserved(sessionID, "cash_sale", "claimed %d, sold %u of good %s at base %s, removed %d of item %u",
                           sale.Claim, sale.Count, FormatLogID(sale.GoodID), FormatLogID(sale.BaseID),
                           count, (unsigned int)equipID);
            return sale.Claim;
        }
        int price = 0;
        if (!ContainedUnitPrice(player, sale.BaseID, sale.GoodID, price))
            return sale.Claim;

        const double full = (double)(float)price * (double)count;
        const double usedUnit = (double)(float)price * (double)Resale::g_UsedEquipmentFraction + USED_PRICE_ROUNDING;
        const double used = (double)count * usedUnit;
        if (full > (double)INT_MAX || used > (double)INT_MAX)
            return sale.Claim;
        int amount = (int)full;
        if (!ArchIsCombinable(item->ArchID))
        {
            const int most = (int)full > (int)used ? (int)full : (int)used;
            amount = sale.Claim < most ? sale.Claim : most;
        }
        if (amount != sale.Claim)
            ReportObserved(sessionID, "cash_sale", "claimed %d, paid %d for %d of good %s", sale.Claim, amount, count,
                           FormatLogID(sale.GoodID));
        return amount;
    }

    // A sale whose item was not removed is not paid.
    void DropSale(SessionState& state, unsigned int sessionID, const char* cause)
    {
        const PendingSale sale = state.Sale;
        state.Sale = PendingSale();
        if (!sale.Active)
            return;
        ReportObserved(sessionID, "cash_no_sale", "claimed %d, not paid: %s", sale.Claim, cause);
    }

    // null in single player and for a session without a player.
    SessionState* MultiplayerState(unsigned int sessionID)
    {
        if (SinglePlayer())
            return nullptr;
        if (!g_Players.IsValid(sessionID))
            return nullptr;
        return &s_Sessions[sessionID];
    }

    // The reputation the dealers of the player's base compare with a good's required one, as the
    // client reads it (CNNDealer::GetBaseFactionFeeling): the feeling towards the player of the
    // faction that owns the object the base docks with. False without such a faction, and then
    // every good is for sale.
    bool BaseFactionFeeling(const PlayerData& player, float& feeling)
    {
        const Universe::IBase* const base = Universe::GetBase(player.CurrentBase);
        const Universe::ISystem* const system = base != nullptr ? Universe::GetSystem(base->SystemID) : nullptr;
        if (system == nullptr)
            return false;
        const unsigned int objectCount = (unsigned int)system->GetObjectCount();
        Universe::SystemObject object;
        for (unsigned int index = 0; index < objectCount; ++index)
        {
            if (!system->GetSystemObject(index, &object) || object.DockWith != player.CurrentBase)
                continue;
            FixedString<16> groupName;
            groupName = object.Reputation.Data;
            const unsigned int group = ::Reputation::GetID(groupName);
            return group != NO_AFFILIATION &&
                   ::Reputation::Vibe::GetGroupFeelingsTowards(player.RepVibe, group, feeling) == VIBE_RESULT_OK;
        }
        return false;
    }

    // The entry of a good the player's base sells, or null.
    const MarketGoodInfo* SoldGood(const PlayerData& player, unsigned int goodID)
    {
        if (player.CurrentBase == 0 || goodID == 0)
            return nullptr;
        BaseEntry* const entry = GetBaseDB()->FindBase(player.CurrentBase);
        if (entry == nullptr || entry->Data == nullptr)
            return nullptr;
        const std::map<unsigned int, MarketGoodInfo>::const_iterator it = entry->Data->Market.find(goodID);
        if (it == entry->Data->Market.end() ||
            (it->second.Type != TRANSACTION_BUY_AND_SELL && it->second.Type != TRANSACTION_SALE_ONLY))
            return nullptr;
        return &it->second;
    }

    // Whether the player's base sells the good only at a higher reputation than the player has
    // now; required and feeling are then set.
    bool ReputationTooLow(const PlayerData& player, unsigned int goodID, float& required, float& feeling)
    {
        const MarketGoodInfo* const sold = SoldGood(player, goodID);
        if (sold == nullptr || !BaseFactionFeeling(player, feeling))
            return false;
        required = sold->MinRep;
        return required > feeling;
    }

    // Logs an item or ship taken without a purchase the server accepted. A stock client
    // announces every purchase first.
    void ReportUnannounced(const PlayerData& player, unsigned int goodID, float required,
                           float feeling)
    {
        ReportImpossible(player.ClientID, "buy_unannounced", "good %s without a purchase, needs %.2f, reputation %.2f",
                         FormatLogID(goodID), (double)required, (double)feeling);
    }

    // The server's equipment list for the client, whose dealer waits for it after a purchase.
    void ResendEquipment(const PlayerData& player)
    {
        const EquipDescVector wire(player.Equipment);
        g_ClientInterface->SendServerSetEquipment(player.ClientID, wire);
    }

    // The client whose packet is being handled, 0 for none.
    unsigned int Sender()
    {
        if (SinglePlayer())
            return 0;
        const unsigned int sender = StringCacheGetSource();
        if (sender == 0 || !g_Players.IsValid(sender))
            return 0;
        return sender;
    }
} // namespace

namespace AntiCheat
{
void ResetSession(unsigned int sessionID)
{
    if (SinglePlayer())
        return;
    s_Sessions[sessionID] = SessionState();
}

void OnLaunch(unsigned int sessionID, const CSrvGameObject* ship)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->Munitions.clear();
    state->HitTimes.clear();
    state->MiningTimes.clear();
    state->Motion.clear();
    state->InLane = false;
    state->MotionQuietUntil = Now() + MOTION_QUIET;
    state->PreviousShipID = state->KnownShipID;
    state->KnownShipID = g_Players[sessionID].ShipObjectID;
    state->ShipChangedAt = Now();
    if (ship != nullptr)
        ScanLaunchers(ship, state->Munitions);
}

void OnBaseEnter(unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->VisitPackages.clear();
    state->Refused = RefusedBuy();
}

void OnBaseExit(unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->Buy = PendingBuy();
    state->Refused = RefusedBuy();
    state->Ammo = PendingAmmo();
    DropSale(*state, sessionID, "the player left the base");
}

void OnTradeLane(unsigned int sessionID, bool isInLane)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->InLane = isInLane;
    state->Motion.clear();
    state->MotionQuietUntil = Now() + MOTION_QUIET;
}

void OnAdminTeleport(unsigned int sessionID, const Vector& target)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->TeleportPending = true;
    state->TeleportTarget = target;
    state->TeleportAt = Now();
}

bool AcceptObjCollision(const SPObjCollisionInfo& info, const CSrvGameObject* target, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    // A client without changes sends this only for its own objects and with a damage that is
    // finite and not negative.
    const unsigned int owner = OwnerOf(target, sessionID);
    const float damage = info.Damage;
    if (owner != sessionID)
    {
        ReportImpossible(sessionID, "obj_collision", "object %s of player %u, source %s",
                         FormatLogID(info.TargetID), owner, FormatLogID(info.SourceID));
        return false;
    }
    if (!std::isfinite(damage) || damage < 0.0f)
    {
        ReportImpossible(sessionID, "obj_collision", "object %s, damage %g",
                         FormatLogID(info.TargetID), (double)damage);
        return false;
    }
    return true;
}

bool AcceptBadLandsCollision(const SPBadLandsObjCollisionInfo& info, const CSrvGameObject* target,
                             unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    const unsigned int owner = OwnerOf(target, sessionID);
    if (owner == sessionID)
        return true;
    ReportImpossible(sessionID, "badlands_collision", "object %s of player %u",
                     FormatLogID(info.ObjectID), owner);
    return false;
}

bool AcceptMunitionCollision(const SPMunitionCollisionInfo& info, const CSrvGameObject* victim,
                             unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];

    // A client without changes reports hits of its own ship, and missiles that hit its own
    // objects.
    const bool ownShipAttacks = info.AttackerID == player.ShipObjectID;
    const unsigned int victimOwner = OwnerOf(victim, sessionID);
    if (!ownShipAttacks && victimOwner != sessionID)
    {
        ReportImpossible(sessionID, "munition_hit", "attacker %s, object %s of player %u, munition %s",
                         FormatLogID(info.AttackerID), FormatLogID(info.ObjectID), victimOwner,
                         FormatLogID(info.ProjectileArchID));
        return false;
    }

    if (!ownShipAttacks)
    {
        // The launcher of the missile can have been destroyed meanwhile, so this is only logged.
        const CSrvGameObject* const attacker = Server_LookupGameObject(info.AttackerID);
        if (attacker == nullptr || attacker->Ceqobj() == nullptr)
            return true;
        std::set<unsigned int> munitions;
        ScanLaunchers(attacker, munitions);
        if (munitions.count(info.ProjectileArchID) == 0)
            ReportObserved(sessionID, "munition_source", "attacker %s carries no launcher of munition %s",
                           FormatLogID(info.AttackerID), FormatLogID(info.ProjectileArchID));
        return true;
    }

    const CSrvGameObject* const ship = Server_LookupGameObject(player.ShipObjectID);
    double rate = 0.0;
    if (ship != nullptr)
        rate = ScanLaunchers(ship, state->Munitions);
    if (state->Munitions.count(info.ProjectileArchID) == 0)
    {
        ReportImpossible(sessionID, "munition_hit", "ship %u carries no launcher of munition %s",
                         player.ShipObjectID, FormatLogID(info.ProjectileArchID));
        return false;
    }
    if (ship == nullptr)
        return true;

    MeasureRate(state->HitTimes, rate, s_HitRateMargin, sessionID, "hit_rate");

    // Compares the distance to the hit object with the range of the gun, and the point of the hit
    // with the object.
    const double range = GunRange(ship, info.ProjectileArchID);
    const CObject* const shipObj = ship->Cobj();
    const CObject* const victimObj = victim->Cobj();
    if (range > 0.0 && shipObj != nullptr && victimObj != nullptr)
    {
        Vector victimPos;
        const double radius = HitObjectRadius(*victimObj, victimPos);
        const double distance = Distance(victimPos, shipObj->GetPosition()) - radius;
        const double allowed = range * (1.0 + s_HitRangeMargin / 100.0) + RANGE_SLACK;
        if (distance > allowed)
            ReportMeasured(sessionID, "hit_range", "object %s %.0f m from the ship, munition %s, %.0f m allowed",
                           FormatLogID(info.ObjectID), distance, FormatLogID(info.ProjectileArchID), allowed);

        const double offset = Distance(info.HitPos, victimPos);
        const double allowedOffset = radius * (1.0 + s_HitRangeMargin / 100.0) + RANGE_SLACK;
        // Also true for a NaN position.
        if (!(offset <= allowedOffset))
            ReportMeasured(sessionID, "hit_position", "impact %.0f m from object %s, %.0f m allowed", offset,
                           FormatLogID(info.ObjectID), allowedOffset);
    }
    return true;
}

bool AcceptMineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                        unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return false;
    const PlayerData& player = g_Players[sessionID];

    // The player must be in space in this system. After the server has moved the player, reports
    // about the old system are accepted for a few seconds.
    const bool settled = LocationSettled(*state, player);
    const bool inSpaceHere = !IsSetID(player.CurrentBase) && systemID == player.SystemID;
    const bool lateReport = !settled && systemID == state->PreviousSystemID && systemID != 0;
    if (!inSpaceHere && !lateReport)
    {
        if (settled)
            ReportImpossible(sessionID, "mining", "system %s, player in system %s base %s",
                             FormatLogID(systemID), FormatLogID(player.SystemID), FormatLogID(player.CurrentBase));
        return false;
    }
    if (!IsFinite(position))
    {
        ReportImpossible(sessionID, "mining", "position not finite");
        return false;
    }

    // The client creates asteroids only near the ship.
    const CSrvGameObject* const ship = IsSetID(player.ShipObjectID)
                                           ? Server_LookupGameObject(player.ShipObjectID)
                                           : nullptr;
    const CObject* const shipObj = ship != nullptr ? ship->Cobj() : nullptr;
    if (inSpaceHere && shipObj != nullptr)
    {
        const double distance = Distance(position, shipObj->GetPosition());
        if (distance > (double)s_MiningReportDistance)
        {
            ReportImpossible(sessionID, "mining", "asteroid %.0f m from the ship", distance);
            return false;
        }
    }

    // A zone near the position must drop this loot. The client computes min + roll * (max - min)
    // / detail with a detail of at least 0.5, so the count is between min and 2 * max - min.
    for (const Universe::IZone* zone = Universe::FirstZone(systemID); zone != nullptr;
         zone = Universe::NextZone(zone))
    {
        const CmnAsteroid::LootableZoneEntry* const loot = zone->GetLootableInfo();
        if (loot == nullptr)
            continue;
        if (loot->DynamicLootContainerID.ID != lootID || loot->DynamicLootCommodityID.ID != secondaryLoot)
            continue;
        const long long minimum = loot->DynamicLootCountMin;
        const long long maximum = 2LL * loot->DynamicLootCountMax - loot->DynamicLootCountMin;
        if ((long long)quantity < minimum || (long long)quantity > maximum)
            continue;
        if (!zone->InZone(position, s_MiningReportDistance))
            continue;

        if (inSpaceHere)
        {
            std::set<unsigned int> munitions;
            const double rate = ship != nullptr ? ScanLaunchers(ship, munitions) : 0.0;
            MeasureRate(state->MiningTimes, rate, s_MiningRateMargin, sessionID, "mining_rate");
        }
        return true;
    }
    ReportImpossible(sessionID, "mining", "no lootable zone drops loot %s / %s x%u near the position",
                     FormatLogID(lootID), FormatLogID(secondaryLoot), quantity);
    return false;
}

bool AcceptObjUpdate(const SPObjUpdateInfo& info, const CSrvGameObject* obj, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return false;
    const PlayerData& player = g_Players[sessionID];

    // A client without changes sends only its own ship.
    const CObject* const cobj = obj->Cobj();
    const unsigned int owner = OwnerOf(obj, 0);
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_SHIP) || owner != sessionID)
    {
        ReportImpossible(sessionID, "obj_update", "object %s of player %u", FormatLogID(info.ObjectID), owner);
        return false;
    }
    const Quaternion& q = info.Orientation;
    const double lengthSq = (double)q.w * q.w + (double)q.x * q.x + (double)q.y * q.y + (double)q.z * q.z;
    if (!IsFinite(info.Position) || !std::isfinite(info.Timestamp) || !std::isfinite(lengthSq) ||
        lengthSq < MIN_QUATERNION_LENGTH_SQ || lengthSq > MAX_QUATERNION_LENGTH_SQ)
    {
        ReportImpossible(sessionID, "obj_update", "object %s, position or orientation not valid",
                         FormatLogID(info.ObjectID));
        return false;
    }

    // Not in a trade lane and not shortly after a launch, a jump or a landing.
    const bool settled = LocationSettled(*state, player);
    const double now = Now();
    const double bound = (double)EngineEquipConsts::g_CruisingSpeed;

    // After an admin teleport the measure starts again at the first position near the target. The
    // wait ends after LOCATION_GRACE seconds.
    if (state->TeleportPending)
    {
        const double elapsed = now - state->TeleportAt;
        const double reach = bound * elapsed * (1.0 + s_TeleportMargin / 100.0) + TELEPORT_SLACK;
        if (elapsed > LOCATION_GRACE)
        {
            state->TeleportPending = false;
        }
        else if (Distance(info.Position, state->TeleportTarget) <= reach)
        {
            state->TeleportPending = false;
            state->Motion.clear();
        }
    }

    if (state->InLane || now < state->MotionQuietUntil || !settled)
    {
        state->Motion.clear();
        return true;
    }
    const double time = info.Timestamp;
    if (!state->Motion.empty())
    {
        const double dt = time - state->Motion.back().Time;
        // The clock of the client starts again with every ship.
        if (dt <= 0.0 || dt > RATE_WINDOW)
            state->Motion.clear();
    }
    if (!state->Motion.empty())
    {
        const MotionSample& last = state->Motion.back();
        const double dt = time - last.Time;
        const double step = Distance(info.Position, last.Position);
        const double allowed = bound * dt * (1.0 + s_TeleportMargin / 100.0) + TELEPORT_SLACK;
        if (step > allowed)
            ReportMeasured(sessionID, "teleport", "%.0f m in %.2f s, %.0f m allowed", step, dt, allowed);
        // Too soon after the last one: measured, but not kept.
        if (dt < MIN_SAMPLE_STEP)
            return true;
    }
    MotionSample sample;
    sample.Time = time;
    sample.Position = info.Position;
    state->Motion.push_back(sample);
    if (state->Motion.size() > MAX_MOTION_SAMPLES)
        state->Motion.pop_front();
    // Keeps the newest sample that is at least SPEED_WINDOW old as the first one.
    while (state->Motion.size() > 2 && time - state->Motion[1].Time >= SPEED_WINDOW)
        state->Motion.pop_front();
    const MotionSample& first = state->Motion.front();
    const double span = time - first.Time;
    if (span >= SPEED_WINDOW)
    {
        const double speed = Distance(info.Position, first.Position) / span;
        const double allowed = bound * (1.0 + s_SpeedMargin / 100.0);
        if (speed > allowed)
            ReportMeasured(sessionID, "speed", "%.0f m/s over %.1f s, %.0f m/s allowed", speed, span, allowed);
    }
    return true;
}

unsigned int QueuedDockBase(unsigned int baseID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID))
        return 0;
    const PlayerData& player = g_Players[sessionID];
    const unsigned int shipID = player.ShipObjectID;
    CStarSystem* const system =
        IsSetID(shipID) ? SysDB_LookupSystem(player.SystemID) : nullptr;
    if (system != nullptr)
    {
        // A solar has the ship in its dock queue from the request until the landing.
        std::list<CSrvGameObject*> solars;
        system->CollectDockableSolars(solars, 0);
        for (const CSrvGameObject* object : solars)
        {
            const CSrvEqObj* const solar = static_cast<const CSrvEqObj*>(object);
            if (!solar->IsShipReadyToLand(shipID))
                continue;
            const CEqObj* const eqobj = solar->Ceqobj();
            if (eqobj == nullptr)
                continue;
            const unsigned int target = eqobj->GetDockTarget();
            if (Universe::GetBase(target) == nullptr)
                continue;
            return target;
        }
    }
    ReportImpossible(sessionID, "dock", "base %s requested, ship %u not inside a docking sphere it queued for",
                     FormatLogID(baseID), shipID);
    return 0;
}

void ObserveHail(unsigned int shipID)
{
    const unsigned int sender = Sender();
    if (sender == 0)
        return;
    const PlayerData& player = g_Players[sender];
    if (IsRecentShip(s_Sessions[sender], player, shipID))
        return;
    ReportObserved(sender, "hail", "ship %u, the sender's ship is %u", shipID, player.ShipObjectID);
}

void ObserveCompletion(const char* check, unsigned int objectID)
{
    const unsigned int sender = Sender();
    if (sender == 0)
        return;
    const PlayerData& player = g_Players[sender];
    if (objectID == player.ShipObjectID)
        return;
    // The client reports the launches and jumps of all ships in its system.
    if (!LocationSettled(s_Sessions[sender], player))
        return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objectID, obj, system) || system == nullptr)
        return;
    const unsigned int systemID = system->GetSystemInfo()->NicknameID;
    if (systemID != player.SystemID)
        ReportObserved(sender, check, "object %s in system %s, the sender is in system %s",
                       FormatLogID(objectID), FormatLogID(systemID), FormatLogID(player.SystemID));
}

void ObserveCommComplete(unsigned int speakerID, unsigned int listenerID)
{
    const unsigned int sender = Sender();
    if (sender == 0)
        return;
    const PlayerData& player = g_Players[sender];
    SessionState& state = s_Sessions[sender];
    if (IsRecentShip(state, player, speakerID) || IsRecentShip(state, player, listenerID))
        return;
    ReportObserved(sender, "comm_complete", "speaker %s, listener %s, the sender's ship is %u",
                   FormatLogID(speakerID), FormatLogID(listenerID), player.ShipObjectID);
}

void ObserveHullStatus(unsigned int sessionID, float oldHealth, float newHealth)
{
    const SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    if (newHealth <= oldHealth + REPAIR_HEALTH_TOLERANCE)
        return;
    if (Now() - state->LastPaymentAt <= REPAIR_PAYMENT_WINDOW)
        return;
    ReportObserved(sessionID, "repair", "hull %.3f to %.3f with no cash request", (double)oldHealth,
                   (double)newHealth);
}

void MeasureTradeDistance(unsigned int sessionID, const CSrvGameObject* ownShip, const CSrvGameObject* partnerShip)
{
    if (SinglePlayer() || ownShip == nullptr || partnerShip == nullptr)
        return;
    const CObject* const own = ownShip->Cobj();
    const CObject* const partner = partnerShip->Cobj();
    if (own == nullptr || partner == nullptr)
        return;
    const double distance = Distance(own->GetPosition(), partner->GetPosition());
    const double allowed = TRADE_DISTANCE * (1.0 + s_TradeDistanceMargin / 100.0);
    if (distance > allowed)
        ReportMeasured(sessionID, "trade_distance", "ships %.0f m apart, %.0f m allowed", distance, allowed);
}

void ReportDetector(const PlayerData& player, const char* reason, long long surplus)
{
    // What the player has more of than at the landing.
    std::map<unsigned int, long long> counts;
    for (const EquipDesc& item : player.Equipment)
        counts[item.ArchID] += item.Count;
    for (const EquipDesc& item : player.EquipSnapshot)
        counts[item.ArchID] -= item.Count;
    std::string items;
    for (const auto& [archID, count] : counts)
    {
        if (count <= 0)
            continue;
        char item[40];
        snprintf(item, sizeof(item), "%s%u x%lld", items.empty() ? "" : ", ", archID, count);
        if (items.size() + strlen(item) > MAX_REPORTED_ITEM_CHARS)
            break;
        items += item;
    }
    char text[512];
    snprintf(text, sizeof(text), "%s, worth over earned %lld, items added since base entry: %s", reason, surplus,
             items.empty() ? "none" : items.c_str());
    WriteLine(player.ClientID, "detector", text);
}

int PackageCountThisVisit(unsigned int sessionID, unsigned int archID)
{
    const SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return 0;
    long long total = 0;
    for (const auto& [packageID, packageCount] : state->VisitPackages)
    {
        const CGoodInfo* const package = GoodList::FindByID(packageID);
        if (package == nullptr)
            continue;
        for (const EquipDesc& addon : package->AddonLow)
        {
            if (addon.ArchID == archID && addon.Count > 0)
                total += (long long)addon.Count * (long long)packageCount;
        }
    }
    return total > (long long)INT_MAX ? INT_MAX : (int)total;
}

bool OnGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    DropSale(*state, sessionID, "a purchase followed");

    // The ammo of a package that has just been paid: its count limits what is charged.
    if (state->Ammo.Active && !state->Ammo.Bought && info.GoodID == state->Ammo.GoodID &&
        info.BaseID == state->Ammo.BaseID && Now() - state->Ammo.PaidAt <= AMMO_PURCHASE_WINDOW)
    {
        state->Ammo.Bought = true;
        if (info.Count < (unsigned int)state->Ammo.MaxCount)
            state->Ammo.MaxCount = (int)info.Count;
        state->Buy = PendingBuy();
        return true;
    }
    state->Ammo = PendingAmmo();

    const CGoodInfo* const good = GoodList::FindByID(info.GoodID);
    const unsigned int archID = Good2Arch(info.GoodID);
    if (archID != 0 && archID == state->Refused.AmmoArchID &&
        Now() - state->Refused.At <= REFUSED_PURCHASE_WINDOW)
    {
        // The ammo of a refused package: no cash request follows it, its price is in the
        // package's.
        state->Buy = PendingBuy();
        return false;
    }
    state->Refused = RefusedBuy();
    const bool packageAmmo = archID != 0 && archID == state->PackageAmmoArchID &&
                             Now() - state->PackageBoughtAt <= AMMO_PURCHASE_WINDOW;
    float required = 0.0f;
    float feeling = 0.0f;
    if (!packageAmmo && ReputationTooLow(player, info.GoodID, required, feeling))
    {
        // Observed: the client's copy of the reputation can be some seconds old, and the
        // original client does not know it at all.
        ReportObserved(sessionID, "buy_reputation", "%u of good %s refused, needs %.2f, reputation %.2f", info.Count,
                       FormatLogID(info.GoodID), (double)required, (double)feeling);
        state->Buy = PendingBuy();
        state->Refused.At = Now();
        state->Refused.ArchID = archID;
        state->Refused.AmmoArchID = good != nullptr && good->FreeAmmoCount > 0 ? good->FreeAmmoArchID : 0;
        state->Refused.CashDue = true;
        state->Refused.Ship = good != nullptr && good->Category == (unsigned)GOOD_CATEGORY_SHIP;
        return false;
    }
    if (good != nullptr && good->FreeAmmoArchID != 0 && good->FreeAmmoCount > 0)
    {
        state->PackageAmmoArchID = good->FreeAmmoArchID;
        state->PackageBoughtAt = Now();
    }
    PendingBuy buy;
    buy.Active = true;
    buy.BaseID = info.BaseID;
    buy.GoodID = info.GoodID;
    buy.Count = info.Count;
    buy.Package = good != nullptr && good->FreeAmmoArchID != 0 && good->FreeAmmoCount > 0;
    buy.Contained = good != nullptr && info.BaseID == player.CurrentBase &&
                    good->Category != (unsigned)GOOD_CATEGORY_SHIP &&
                    good->Category != (unsigned)GOOD_CATEGORY_SHIP_HULL && info.Count > 0 &&
                    info.Count <= (unsigned int)INT_MAX;
    state->Buy = buy;
    return true;
}

void OnGoodSell(const GFGoodSellInfo& info, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->Buy = PendingBuy();
    state->Ammo = PendingAmmo();
    if (!state->Sale.Active || state->Sale.Sold)
    {
        DropSale(*state, sessionID, "a second sale followed");
        return;
    }
    state->Sale.Sold = true;
    state->Sale.BaseID = info.BaseID;
    state->Sale.GoodID = info.GoodID;
    state->Sale.Count = info.Count;
}

bool CashChange(int& delta, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    if (state->Refused.CashDue && !state->Refused.Ship && delta <= 0 &&
        Now() - state->Refused.At <= REFUSED_PURCHASE_WINDOW)
    {
        state->Refused.CashDue = false;
        g_ClientInterface->SendServerSetCash(sessionID, player.GetCash());
        return false;
    }
    const PendingBuy buy = state->Buy;
    state->Buy = PendingBuy();
    state->Ammo = PendingAmmo();
    DropSale(*state, sessionID, "another cash request followed");
    state->LastPaymentAt = Now();

    // The payment of a purchase whose price the server knows. Ammo of a package is charged when
    // it is added.
    if (buy.Active && buy.Contained)
    {
        int price = 0;
        if (!ContainedUnitPrice(player, buy.BaseID, buy.GoodID, price))
            return true;
        const long long cost = (long long)price * (long long)buy.Count;
        if (cost > (long long)INT_MAX)
            return true;
        const int amount = -(int)cost;
        if (buy.Package)
        {
            const CGoodInfo* const good = GoodList::FindByID(buy.GoodID);
            const unsigned int ammoGood = Arch2Good(good->FreeAmmoArchID);
            int ammoPrice = 0;
            if (!ContainedUnitPrice(player, buy.BaseID, ammoGood, ammoPrice))
                return true;
            state->Ammo.Active = true;
            state->Ammo.PaidAt = Now();
            state->Ammo.ArchID = good->FreeAmmoArchID;
            state->Ammo.GoodID = ammoGood;
            state->Ammo.BaseID = buy.BaseID;
            state->Ammo.MaxCount = good->FreeAmmoCount;
            delta = amount;
            return true;
        }
        if (amount != delta)
            ReportObserved(sessionID, "cash_buy", "claimed %d, charged %d for %u of good %s", delta, amount,
                           buy.Count, FormatLogID(buy.GoodID));
        delta = amount;
        return true;
    }

    // The payment of a sale. OnRemoveItem pays it.
    if (delta <= 0)
        return true;
    state->Sale.Active = true;
    state->Sale.Claim = delta;
    return false;
}

bool AcceptSetCash(int& cash, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    if (state->Refused.CashDue && state->Refused.Ship)
    {
        state->Refused.CashDue = false;
        g_ClientInterface->SendServerSetCash(sessionID, player.GetCash());
        return false;
    }
    const PendingBuy buy = state->Buy;
    state->Buy = PendingBuy();
    state->Ammo = PendingAmmo();
    DropSale(*state, sessionID, "a ship purchase followed");
    state->LastPaymentAt = Now();

    // A client without changes sets the cash only when it buys a ship.
    const CGoodInfo* const package = buy.Active ? GoodList::FindByID(buy.GoodID) : nullptr;
    if (package == nullptr || package->Category != (unsigned)GOOD_CATEGORY_SHIP || buy.BaseID == 0 ||
        buy.BaseID != player.CurrentBase)
    {
        ReportImpossible(sessionID, "set_cash", "cash %d outside a ship purchase", cash);
        return false;
    }
    // The equipment of the package counts as bought here until the player leaves the base.
    ++state->VisitPackages[package->ID];
    const double bound = (double)player.GetCash() + ShipTradeBound(player, *package);
    if ((double)cash <= bound)
        return true;
    const int capped = bound >= (double)INT_MAX ? INT_MAX : (int)bound;
    ReportObserved(sessionID, "set_cash", "claimed %d, capped at %d for ship package %s", cash, capped,
                   FormatLogID(buy.GoodID));
    cash = capped;
    return true;
}

bool AcceptAddItem(unsigned int archID, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    const RefusedBuy& refused = state->Refused;
    if (archID != 0 && Now() - refused.At <= REFUSED_PURCHASE_WINDOW &&
        (archID == refused.ArchID || archID == refused.AmmoArchID))
    {
        ResendEquipment(player);
        return false;
    }
    const unsigned int goodID = Arch2Good(archID);
    // The purchase announced last, which OnGoodBuy accepted, or the ammo of its package.
    if (state->Buy.Active && state->Buy.GoodID == goodID && state->Buy.BaseID == player.CurrentBase)
        return true;
    if (archID == state->PackageAmmoArchID && Now() - state->PackageBoughtAt <= AMMO_PURCHASE_WINDOW)
        return true;
    float required = 0.0f;
    float feeling = 0.0f;
    if (!ReputationTooLow(player, goodID, required, feeling))
        return true;
    ReportUnannounced(player, goodID, required, feeling);
    ResendEquipment(player);
    return false;
}

bool AcceptMount(unsigned int archID, const char* hardpoint, unsigned int sessionID)
{
    if (MultiplayerState(sessionID) == nullptr || g_Players[sessionID].CanMount(archID, hardpoint))
        return true;
    ReportImpossible(sessionID, "mount", "item %s on hardpoint \"%s\" of ship %s", FormatLogID(archID),
                     hardpoint != nullptr ? hardpoint : "", FormatLogID(g_Players[sessionID].GetShipArchetype()));
    return false;
}

bool AcceptModifyItem(unsigned short equipID, const char* hardpoint, int count,
                      bool mounted, unsigned int sessionID)
{
    if (MultiplayerState(sessionID) == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    const EquipDesc* const item = player.Equipment.FindEquipmentItem(equipID);
    if (item == nullptr)
        return true;
    // An item that stays where it is mounted is not checked again.
    const bool stays = item->Equipped && hardpoint != nullptr && strcmp(item->Hardpoint.Value, hardpoint) == 0;
    if (mounted && !stays && !AcceptMount(item->ArchID, hardpoint, sessionID))
    {
        ResendEquipment(player);
        return false;
    }
    if (count <= item->Count)
        return true;
    const unsigned int goodID = Arch2Good(item->ArchID);
    float required = 0.0f;
    float feeling = 0.0f;
    if (!ReputationTooLow(player, goodID, required, feeling))
        return true;
    ReportUnannounced(player, goodID, required, feeling);
    ResendEquipment(player);
    return false;
}

bool AcceptEquipment(const EquipDescList& equipment, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    if (state->Refused.Ship)
    {
        ResendEquipment(player);
        return false;
    }
    // The items the list has more of than the player.
    std::map<unsigned int, long long> added;
    for (std::list<EquipDesc>::const_iterator it = equipment.begin(); it != equipment.end(); ++it)
        added[it->ArchID] += it->Count;
    for (std::list<EquipDesc>::const_iterator it = player.Equipment.begin(); it != player.Equipment.end(); ++it)
        added[it->ArchID] -= it->Count;
    for (std::map<unsigned int, long long>::const_iterator it = added.begin(); it != added.end(); ++it)
    {
        if (it->second <= 0 || it->second <= (long long)PackageCountThisVisit(sessionID, it->first))
            continue;
        const unsigned int goodID = Arch2Good(it->first);
        float required = 0.0f;
        float feeling = 0.0f;
        if (!ReputationTooLow(player, goodID, required, feeling))
            continue;
        ReportUnannounced(player, goodID, required, feeling);
        ResendEquipment(player);
        return false;
    }
    return true;
}

bool AcceptShipArch(unsigned int shipArchID, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    const PlayerData& player = g_Players[sessionID];
    if (state->Refused.Ship)
    {
        g_ClientInterface->SendServerSetShipArch(sessionID, player.GetShipArchetype());
        return false;
    }
    if (shipArchID == player.GetShipArchetype())
        return true;
    BaseEntry* const entry = GetBaseDB()->FindBase(player.CurrentBase);
    if (entry == nullptr || entry->Data == nullptr)
        return true;
    // The packages of this ship: one bought during the visit or for sale to the player is enough.
    unsigned int refusedGood = 0;
    float required = 0.0f;
    float feeling = 0.0f;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = entry->Data->Market.begin();
         it != entry->Data->Market.end(); ++it)
    {
        const CGoodInfo* const package = GoodList::FindByID(it->second.GoodID);
        if (package == nullptr || package->Category != (unsigned)GOOD_CATEGORY_SHIP)
            continue;
        const CGoodInfo* const hull = GoodList::FindByID(package->HullGoodID);
        if (hull == nullptr || hull->ShipArchID != shipArchID || SoldGood(player, package->ID) == nullptr)
            continue;
        if (state->VisitPackages.count(package->ID) != 0 ||
            !ReputationTooLow(player, package->ID, required, feeling))
            return true;
        refusedGood = package->ID;
    }
    if (refusedGood == 0)
        return true;
    ReportUnannounced(player, refusedGood, required, feeling);
    g_ClientInterface->SendServerSetShipArch(sessionID, player.GetShipArchetype());
    return false;
}

bool AcceptCollisionGroups(unsigned int sessionID)
{
    const SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr || !state->Refused.Ship)
        return true;
    g_ClientInterface->SendServerSetCollisionGroups(sessionID, g_Players[sessionID].GetCollisionGroups());
    return false;
}

bool AcceptHullStatus(unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr || !state->Refused.Ship)
        return true;
    state->Refused = RefusedBuy();
    g_ClientInterface->SendServerSetHullStatus(sessionID, g_Players[sessionID].GetRelativeHealth());
    return false;
}

void OnAddItem(unsigned int archID, int count, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    DropSale(*state, sessionID, "an item add followed");
    if (!state->Ammo.Active)
        return;
    const PendingAmmo ammo = state->Ammo;
    // Ammo comes directly after its purchase, so any other item ends the package.
    state->Ammo = PendingAmmo();
    if (!ammo.Bought)
        return;
    if (archID != ammo.ArchID || count <= 0)
        return;
    PlayerData& player = g_Players[sessionID];
    int price = 0;
    if (!ContainedUnitPrice(player, ammo.BaseID, ammo.GoodID, price))
        return;
    // Ammo beyond the purchase is not charged.
    const int charged = count < ammo.MaxCount ? count : ammo.MaxCount;
    const long long cost = (long long)price * (long long)charged;
    if (cost <= 0 || cost > (long long)INT_MAX)
        return;
    player.AdjustCash(-(int)cost, false);
}

void OnRemoveItem(unsigned short equipID, int count, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->Ammo = PendingAmmo();
    if (!state->Sale.Sold)
    {
        DropSale(*state, sessionID, "a removal followed with no sale");
        return;
    }
    const PendingSale sale = state->Sale;
    state->Sale = PendingSale();
    PlayerData& player = g_Players[sessionID];
    player.AdjustCash(SaleAmount(player, sale, equipID, count, sessionID), false);
}
} // namespace AntiCheat
