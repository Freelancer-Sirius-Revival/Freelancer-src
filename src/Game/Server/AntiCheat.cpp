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
#include "Decomp/BitCast.h"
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

// The keys of decomp_extended.ini this file reads, and the state of each session.
namespace
{
    constexpr double DEFAULT_MARGIN_PERCENT = 100.0;
    constexpr float DEFAULT_MINING_REPORT_DISTANCE = 2000.0f;
    constexpr double NO_PAYMENT_TIME = -1.0e9;
    constexpr int REPORT_HIT_INTERVAL = 100;
    constexpr float REPAIR_HEALTH_TOLERANCE = 0.001f;
    constexpr int MAX_REPORTED_ITEM_CHARS = 400;
    constexpr double RATE_GRACE_SECONDS = 1.0;

    // Measured values are logged at all ([AntiCheat] log_measured).
    bool s_LogMeasured = true;
    // How far a measured value may exceed the server's value before it is logged, in percent.
    double s_HitRateMargin = DEFAULT_MARGIN_PERCENT;
    double s_HitRangeMargin = DEFAULT_MARGIN_PERCENT;
    double s_MiningRateMargin = DEFAULT_MARGIN_PERCENT;
    double s_SpeedMargin = DEFAULT_MARGIN_PERCENT;
    double s_TeleportMargin = DEFAULT_MARGIN_PERCENT;
    double s_TradeDistanceMargin = DEFAULT_MARGIN_PERCENT;
    // How far a mined asteroid may lie from the reporting ship and outside its loot zone
    // ([AntiCheat] mining_report_distance).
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
                             "Distance from the shooting ship to the hit object beyond the gun's "
                             "range, and of the reported impact point from the hit object beyond "
                             "its radius, before the hit is logged (plus 100 m for lag).")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "mining_rate_margin", &s_MiningRateMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Percentage by which mining reports may exceed the number of shots the "
                             "ship can fire in ten seconds before the server logs the discrepancy.")
            .AtLeast(0.0),
        DecompExtended::Double("AntiCheat", "speed_margin", &s_SpeedMargin, DEFAULT_MARGIN_PERCENT,
                             DecompExtended::SIDE_SERVER, "percent",
                             "Tolerance above cruise speed for the two-second "
                             "average. The server skips trade lanes and the first "
                             "few seconds after a launch, jump or lane exit.")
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

    // Seconds over which hit and mining reports are counted.
    const double RATE_WINDOW = 10.0;
    // Seconds after a change of a session's system, base or ship in which a report naming the
    // old one is accepted or ignored without a line.
    const double LOCATION_GRACE = 10.0;
    // Seconds after a launch, a jump or a trade lane in which the ship's motion is not measured.
    const double MOTION_QUIET = 10.0;
    // Seconds over which the average speed is measured.
    const double SPEED_WINDOW = 2.0;
    // Position reports kept for the speed measure, and the client time a kept report is at
    // least apart from the one before.
    const size_t MAX_MOTION_SAMPLES = 64;
    const double MIN_SAMPLE_STEP = 0.05;
    // Metres a position report may stray beyond cruise speed times the time since the last one.
    const double TELEPORT_SLACK = 50.0;
    // Metres a hit may lie beyond the gun's range or the hit object's radius, for lag.
    const double RANGE_SLACK = 100.0;
    // The default of the client's [Trade] max_distance: the distance up to which it trades.
    const double TRADE_DISTANCE = 1500.0;
    // Seconds before a higher hull health within which a cash request makes it a repair.
    const double REPAIR_PAYMENT_WINDOW = 5.0;
    // The default of the client's [Market] max_good_price, the highest unit price it charges.
    const float CLIENT_MAX_GOOD_PRICE = 9999999.0f;
    // The rounding term of the client's used-equipment price.
    const double USED_PRICE_ROUNDING = 0.4999989867210388;
    // The squared length an orientation quaternion lies within.
    const double MIN_QUATERNION_LENGTH_SQ = 0.81;
    const double MAX_QUATERNION_LENGTH_SQ = 1.21;
    // Seconds after a package's cash request within which the market purchase of its ammo
    // counts as part of it. The client sends both at once; a later purchase of that ammo is the
    // player's own.
    const double AMMO_PURCHASE_WINDOW = 2.0;
    // Lines one session may write per second; the rest are counted and summed up in one line.
    const unsigned int LINES_PER_SECOND = 5;

    // A purchase the server saw (GFGoodBuy) and whose cash request it expects next.
    struct PendingBuy
    {
        bool Active = false;
        // At the player's base, not a ship, a count the client can send.
        bool Contained = false;
        // The good comes with an ammo package.
        bool Package = false;
        unsigned int BaseID = 0;
        unsigned int GoodID = 0;
        unsigned int Count = 0;
    };

    // The ammo of a package whose launcher the cash request paid. The client buys it from the
    // market right after the cash request and then adds it; it is charged when it is added.
    struct PendingAmmo
    {
        bool Active = false;
        // The market purchase of the ammo was seen.
        bool Bought = false;
        // When the launcher's cash request arrived.
        double PaidAt = 0.0;
        unsigned int ArchID = 0;
        unsigned int GoodID = 0;
        unsigned int BaseID = 0;
        int MaxCount = 0;
    };

    // A sale: the client's cash claim, then GFGoodSell, then the item's removal. The claim is
    // held until the removal pays it.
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
        // Hits so far per check.
        std::map<std::string, unsigned int> Hits;
        // The second of the server clock lines were last written in, their count, and the lines
        // held back since.
        long long LineSecond = -1;
        unsigned int LinesInSecond = 0;
        unsigned int Suppressed = 0;

        // The system, base and ship last seen, the ones before, and when they changed.
        unsigned int KnownSystemID = 0;
        unsigned int KnownBaseID = 0;
        unsigned int PreviousSystemID = 0;
        double LocationChangedAt = 0.0;
        unsigned int KnownShipID = 0;
        unsigned int PreviousShipID = 0;
        double ShipChangedAt = 0.0;

        // The munition archetypes of every launcher the ship carried since its launch.
        std::set<unsigned int> Munitions;
        // Server times of hit reports of the own ship's shots and of mining reports.
        std::deque<double> HitTimes;
        std::deque<double> MiningTimes;

        // Position reports of the ship (client time), and when motion is measured again.
        std::deque<MotionSample> Motion;
        bool InLane = false;
        double MotionQuietUntil = 0.0;
        // An admin teleport the server carried out and whose arrival report it expects: the
        // target and when it was sent.
        bool TeleportPending = false;
        Vector TeleportTarget = {0.0f, 0.0f, 0.0f};
        double TeleportAt = 0.0;

        PendingBuy Buy;
        PendingAmmo Ammo;
        PendingSale Sale;
        // When the client last sent a cash request in a base.
        double LastPaymentAt = NO_PAYMENT_TIME;
        // The ship packages bought during the current base visit: good id, purchases.
        std::map<unsigned int, unsigned int> VisitPackages;
    };

    std::map<unsigned int, SessionState> s_Sessions;

    double Now()
    {
        return g_ElapsedTimeAccum;
    }

    // Printable ASCII only: a name the client chose cannot break or forge a log line.
    std::string Narrow(wchar_t const* text)
    {
        std::string out;
        while (text != nullptr && *text != L'\0')
        {
            wchar_t const ch = *text;
            out.append(1, (ch >= L' ' && ch <= L'~') ? (char)ch : '?');
            ++text;
        }
        return out;
    }

    // The character and account name of a player, as the cheat report gives them.
    void PlayerNames(PlayerData const& player, std::string& character, std::string& account)
    {
        FmtStr nameA;
        FmtStr nameB;
        wchar_t const* resolved = nullptr;
        int const vibe = player.RepVibe;
        if (::Reputation::Vibe::GetName(vibe, nameA, nameB, resolved) != VIBE_RESULT_NOT_FOUND && resolved != nullptr)
            character = Narrow(resolved);
        else
            character = ">>>BAD   NAME<<<";
        account = Narrow(player.AccountName);
    }

    void PrintLine(unsigned int sessionID, char const* check, char const* text)
    {
        std::string character = "?";
        std::string account = "?";
        if (g_Players.IsValid(sessionID))
            PlayerNames(g_Players[sessionID], character, account);
        g_Fdump(FDUMP_ERROR, "LOG: anticheat %s by %s (%s) client %u: %s", check, character.c_str(),
                account.c_str(), sessionID, text);
    }

    // Starts a new second of the session's line budget; the lines held back in the last one are
    // summed up in one line.
    void StartLineSecond(SessionState& state, unsigned int sessionID)
    {
        long long const second = (long long)std::floor(Now());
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

    // Writes a line within the session's budget of LINES_PER_SECOND.
    void WriteLine(unsigned int sessionID, char const* check, char const* text)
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

    // Counts a hit of check and writes the first one and every 100th after it.
    void Report(char const* kind, unsigned int sessionID, char const* check, char const* format,
                va_list args)
    {
        SessionState& state = s_Sessions[sessionID];
        StartLineSecond(state, sessionID);
        unsigned int const hit = ++state.Hits[check];
        if (hit % REPORT_HIT_INTERVAL != 1)
            return;
        char detail[256];
        vsnprintf(detail, sizeof(detail), format, args);
        char text[320];
        snprintf(text, sizeof(text), "%s, hit %u: %s", kind, hit, detail);
        WriteLine(sessionID, check, text);
    }

    // A report a stock client cannot send.
    void ReportImpossible(unsigned int sessionID, char const* check, char const* format, ...)
    {
        va_list args;
        va_start(args, format);
        Report("impossible", sessionID, check, format, args);
        va_end(args);
    }

    // A value over what the server computes; the report is kept.
    void ReportMeasured(unsigned int sessionID, char const* check, char const* format, ...)
    {
        if (!s_LogMeasured)
            return;
        va_list args;
        va_start(args, format);
        Report("measured", sessionID, check, format, args);
        va_end(args);
    }

    // A report the server keeps and only records.
    void ReportObserved(unsigned int sessionID, char const* check, char const* format, ...)
    {
        va_list args;
        va_start(args, format);
        Report("observed", sessionID, check, format, args);
        va_end(args);
    }

    // True once the player's system and base have stayed the same for LOCATION_GRACE seconds.
    bool LocationSettled(SessionState& state, PlayerData const& player)
    {
        double const now = Now();
        if (state.KnownSystemID != player.SystemID || state.KnownBaseID != player.CurrentBase)
        {
            state.PreviousSystemID = state.KnownSystemID;
            state.KnownSystemID = player.SystemID;
            state.KnownBaseID = player.CurrentBase;
            state.LocationChangedAt = now;
        }
        return now - state.LocationChangedAt >= LOCATION_GRACE;
    }

    // True when shipID is the player's ship, or the one it had until less than LOCATION_GRACE
    // seconds ago (a report sent just before the ship died or landed).
    bool IsRecentShip(SessionState& state, PlayerData const& player, unsigned int shipID)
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

    // The player owning obj, as the client tests it: an object that is no CSimple counts as the
    // sender's.
    unsigned int OwnerOf(CSrvGameObject const* obj, unsigned int sessionID)
    {
        CSimple const* const simple = obj->Csimple();
        return simple != nullptr ? simple->GetOwnerPlayer() : sessionID;
    }

    double Distance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    bool IsFinite(Vector const& v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

    // A station can have no render extent on the server. Its physical bounds include
    // attached parts and need not be centred on the model origin.
    double HitObjectRadius(CObject const& object, Vector& center)
    {
        if (object.BodyPtr != nullptr)
        {
            float const radius = object.GetPhysicalRadiusR(center);
            if (radius > 0.0f && std::isfinite(radius) && IsFinite(center))
                return radius;
        }

        center = object.GetPosition();
        float const radius = object.GetRadius();
        return radius > 0.0f && std::isfinite(radius) ? radius : 0.0;
    }

    // Adds the munitions of every launcher obj carries (destroyed ones included) to munitions
    // and returns the projectiles per second they fire together.
    double ScanLaunchers(CSrvGameObject const* obj, std::set<unsigned int>& munitions)
    {
        CEqObj* const eqobj = obj->Ceqobj();
        if (eqobj == nullptr)
            return 0.0;
        double rate = 0.0;
        EquipManager& equipment = eqobj->GetEquipManager();
        EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
        for (CEquip* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
        {
            CELauncher const* const launcher = CELauncher::Cast(equip);
            if (launcher == nullptr)
                continue;
            Archetype::CProjectileArchetype const* const projectile = launcher->ProjectileArch();
            if (projectile != nullptr)
                munitions.insert(projectile->GetID());
            Archetype::CLauncherArchetype const* const arch = launcher->LauncherArch();
            if (arch != nullptr && arch->RefireDelay > 0.0f)
                rate += (double)launcher->GetProjectilesPerFire() / (double)arch->RefireDelay;
        }
        return rate;
    }

    // The longest range of obj's guns that fire munitionID; 0 when no gun fires it.
    double GunRange(CSrvGameObject const* obj, unsigned int munitionID)
    {
        CEqObj* const eqobj = obj->Ceqobj();
        if (eqobj == nullptr)
            return 0.0;
        double range = 0.0;
        EquipManager& equipment = eqobj->GetEquipManager();
        EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
        for (CEquip* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
        {
            CEGun const* const gun = CEGun::Cast(equip);
            if (gun == nullptr)
                continue;
            Archetype::CProjectileArchetype const* const projectile = gun->ProjectileArch();
            if (projectile == nullptr || projectile->GetID() != munitionID)
                continue;
            double const gunRange = (double)gun->GetMunitionRange();
            if (gunRange > range)
                range = gunRange;
        }
        return range;
    }

    // Logs when more reports arrived within RATE_WINDOW than perSecond allows.
    void MeasureRate(std::deque<double>& times, double perSecond, double margin, unsigned int sessionID,
                     char const* check)
    {
        double const now = Now();
        times.push_back(now);
        while (now - times.front() > RATE_WINDOW)
            times.pop_front();
        if (perSecond <= 0.0)
            return;
        // One second more for reports that arrive together.
        double const allowed = (RATE_WINDOW + RATE_GRACE_SECONDS) * perSecond * (1.0 + margin / 100.0);
        if ((double)times.size() > allowed)
            ReportMeasured(sessionID, check, "%u reports in %.0f s, %.1f allowed", (unsigned int)times.size(),
                           RATE_WINDOW, allowed);
    }

    // The unit price the stock client charges at baseID for goodID, when the server can compute
    // it: the base has no price variance (the client's price is then the stored price, truncated)
    // and the price lies within the client's limits.
    bool ContainedUnitPrice(PlayerData const& player, unsigned int baseID, unsigned int goodID, int& price)
    {
        if (baseID == 0 || baseID != player.CurrentBase)
            return false;
        if (GoodList::FindByID(goodID) == nullptr)
            return false;
        BaseEntry* const entry = GetBaseDB()->FindBase(baseID);
        if (entry == nullptr || entry->Data == nullptr)
            return false;
        if (entry->Data->GetPriceVariance() != 0.0f)
            return false;
        float value = 0.0f;
        if (pub::Market::GetPrice(baseID, goodID, value) != 0)
            return false;
        if (!(value >= 0.0f) || value > CLIENT_MAX_GOOD_PRICE)
            return false;
        price = (int)value;
        return true;
    }

    // The base's price of the good of archetype archID, 0 when it has none.
    double ArchPrice(unsigned int baseID, unsigned int archID)
    {
        CGoodInfo const* const good = GoodList::FindByArchetype(archID);
        if (good == nullptr)
            return 0.0;
        float value = 0.0f;
        if (pub::Market::GetPrice(baseID, good->ID, value) != 0 || !(value > 0.0f))
            return 0.0;
        return (double)value;
    }

    // The most a ship purchase can raise the balance by: the full value of the old hull and of
    // the old loadout at the base's prices, and of the new package's equipment, which the
    // dealer credits when it stays with the dealer. The resale fractions count at least 1. At a
    // base with a price variance v the client's prices reach the stored price times 1 + |v|, so
    // the prices count that much.
    double ShipTradeBound(PlayerData const& player, CGoodInfo const& package)
    {
        unsigned int const baseID = player.CurrentBase;
        double const shipFraction = Resale::g_ShipFraction > 1.0f ? (double)Resale::g_ShipFraction : 1.0;
        double const usedFraction =
            Resale::g_UsedEquipmentFraction > 1.0f ? (double)Resale::g_UsedEquipmentFraction : 1.0;
        double priceScale = 1.0;
        BaseEntry* const entry = GetBaseDB()->FindBase(baseID);
        if (entry != nullptr && entry->Data != nullptr)
            priceScale += std::fabs((double)entry->Data->GetPriceVariance());
        double bound = 0.0;

        CGoodInfo const* const hull = GoodListGet()->FindByShipArch(player.GetShipArchetype());
        float hullPrice = 0.0f;
        if (hull != nullptr && pub::Market::GetPrice(baseID, hull->ID, hullPrice) == 0 && hullPrice > 0.0f)
            bound += (double)hullPrice * priceScale * shipFraction + 1.0;

        for (std::list<EquipDesc>::const_iterator it = player.Equipment.begin(); it != player.Equipment.end(); ++it)
            bound += (ArchPrice(baseID, it->ArchID) * priceScale * usedFraction + 1.0) * (double)it->Count;
        for (std::vector<EquipDesc>::const_iterator it = package.AddonLow.begin(); it != package.AddonLow.end();
             ++it)
            bound += (ArchPrice(baseID, it->ArchID) * priceScale + 1.0) * (double)it->Count;
        return bound;
    }

    // What a sale pays when its item is removed. A removal whose item, good or count differ
    // from the sale GFGoodSell announced, or a sale at another base, is logged and pays the
    // claim, and so does a sale the server cannot price. Otherwise a stackable item sells at
    // the full price. Any other item sells at the full price or, when the client counts it as
    // used, at the used price scaled by its health; the server does not know which, so it pays
    // the claim up to the higher of the two at full health.
    int SaleAmount(PlayerData& player, PendingSale const& sale, unsigned short equipID, int count,
                   unsigned int sessionID)
    {
        EquipDesc const* const item = player.Equipment.FindEquipmentItem(equipID);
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

        double const full = (double)(float)price * (double)count;
        double const usedUnit = (double)(float)price * (double)Resale::g_UsedEquipmentFraction + USED_PRICE_ROUNDING;
        double const used = (double)count * usedUnit;
        if (full > (double)INT_MAX || used > (double)INT_MAX)
            return sale.Claim;
        int amount = (int)full;
        if (!ArchIsCombinable(item->ArchID))
        {
            int const most = (int)full > (int)used ? (int)full : (int)used;
            amount = sale.Claim < most ? sale.Claim : most;
        }
        if (amount != sale.Claim)
            ReportObserved(sessionID, "cash_sale", "claimed %d, paid %d for %d of good %s", sale.Claim, amount, count,
                           FormatLogID(sale.GoodID));
        return amount;
    }

    // Ends a held sale payment that no sale completed: it is not paid, and logged with what
    // ended it.
    void DropSale(SessionState& state, unsigned int sessionID, char const* cause)
    {
        PendingSale const sale = state.Sale;
        state.Sale = PendingSale();
        if (!sale.Active)
            return;
        ReportObserved(sessionID, "cash_no_sale", "claimed %d, not paid: %s", sale.Claim, cause);
    }

    // The player's own state, or null outside multiplayer or for a session without a player.
    SessionState* MultiplayerState(unsigned int sessionID)
    {
        if (SinglePlayer())
            return nullptr;
        if (!g_Players.IsValid(sessionID))
            return nullptr;
        return &s_Sessions[sessionID];
    }

    // The session whose packet is being handled, when it has a player.
    unsigned int Sender()
    {
        if (SinglePlayer())
            return 0;
        unsigned int const sender = StringCacheGetSource();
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

void OnLaunch(unsigned int sessionID, CSrvGameObject* ship)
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
}

void OnBaseExit(unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->Buy = PendingBuy();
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

void OnAdminTeleport(unsigned int sessionID, Vector const& target)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    state->TeleportPending = true;
    state->TeleportTarget = target;
    state->TeleportAt = Now();
}

bool AcceptObjCollision(SPObjCollisionInfo const& info, CSrvGameObject* target, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    // The stock client sends this only for objects it owns, with a damage computed from speeds
    // and masses (finite, not negative).
    unsigned int const owner = OwnerOf(target, sessionID);
    float const damage = BitCast<float>(info.DamageBits);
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

bool AcceptBadLandsCollision(SPBadLandsObjCollisionInfo const& info, CSrvGameObject* target,
                             unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    unsigned int const owner = OwnerOf(target, sessionID);
    if (owner == sessionID)
        return true;
    ReportImpossible(sessionID, "badlands_collision", "object %s of player %u",
                     FormatLogID(info.ObjectID), owner);
    return false;
}

bool AcceptMunitionCollision(SPMunitionCollisionInfo const& info, CSrvGameObject* victim,
                             unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return true;
    PlayerData& player = g_Players[sessionID];

    // A stock client reports the hits of its own ship's shots, and missile hits on objects it
    // owns.
    bool const ownShipAttacks = info.AttackerID == player.ShipObjectID;
    unsigned int const victimOwner = OwnerOf(victim, sessionID);
    if (!ownShipAttacks && victimOwner != sessionID)
    {
        ReportImpossible(sessionID, "munition_hit", "attacker %s, object %s of player %u, munition %s",
                         FormatLogID(info.AttackerID), FormatLogID(info.ObjectID), victimOwner,
                         FormatLogID(info.ProjectileArchID));
        return false;
    }

    if (!ownShipAttacks)
    {
        // Another object's missile: that object should carry a launcher of it. Its launcher may
        // have been destroyed and removed while the missile flew, so this is only recorded.
        CSrvGameObject const* const attacker = Server_LookupGameObject(info.AttackerID);
        if (attacker == nullptr || attacker->Ceqobj() == nullptr)
            return true;
        std::set<unsigned int> munitions;
        ScanLaunchers(attacker, munitions);
        if (munitions.count(info.ProjectileArchID) == 0)
            ReportObserved(sessionID, "munition_source", "attacker %s carries no launcher of munition %s",
                           FormatLogID(info.AttackerID), FormatLogID(info.ProjectileArchID));
        return true;
    }

    CSrvGameObject const* const ship = Server_LookupGameObject(player.ShipObjectID);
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

    // The hit object's surface against the gun's range, and the reported impact point against
    // the hit object, both as the server holds the objects.
    double const range = GunRange(ship, info.ProjectileArchID);
    CObject const* const shipObj = ship->Cobj();
    CObject const* const victimObj = victim->Cobj();
    if (range > 0.0 && shipObj != nullptr && victimObj != nullptr)
    {
        Vector victimPos;
        double const radius = HitObjectRadius(*victimObj, victimPos);
        double const distance = Distance(victimPos, shipObj->GetPosition()) - radius;
        double const allowed = range * (1.0 + s_HitRangeMargin / 100.0) + RANGE_SLACK;
        if (distance > allowed)
            ReportMeasured(sessionID, "hit_range", "object %s %.0f m from the ship, munition %s, %.0f m allowed",
                           FormatLogID(info.ObjectID), distance, FormatLogID(info.ProjectileArchID), allowed);

        Vector hit;
        hit.x = BitCast<float>(info.HitPosX);
        hit.y = BitCast<float>(info.HitPosY);
        hit.z = BitCast<float>(info.HitPosZ);
        double const offset = Distance(hit, victimPos);
        double const allowedOffset = radius * (1.0 + s_HitRangeMargin / 100.0) + RANGE_SLACK;
        if (!(offset <= allowedOffset))
            ReportMeasured(sessionID, "hit_position", "impact %.0f m from object %s, %.0f m allowed", offset,
                           FormatLogID(info.ObjectID), allowedOffset);
    }
    return true;
}

bool AcceptMineAsteroid(unsigned int systemID, Vector const& position, unsigned int lootID,
                        unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return false;
    PlayerData& player = g_Players[sessionID];

    // A stock client reports from space, in the system it flies in. Reports sent before the
    // server moved the player (a forced landing in another system) still name the old system
    // for a few seconds; they are handled as before, in the system they name.
    bool const settled = LocationSettled(*state, player);
    bool const inSpaceHere = (player.CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0 && systemID == player.SystemID;
    bool const lateReport = !settled && systemID == state->PreviousSystemID && systemID != 0;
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

    // The mined asteroid flies near the camera, so near the ship.
    CSrvGameObject const* const ship = (player.ShipObjectID & FLIDMaker::ID_VALUE_MASK) != 0
                                           ? Server_LookupGameObject(player.ShipObjectID)
                                           : nullptr;
    CObject const* const shipObj = ship != nullptr ? ship->Cobj() : nullptr;
    if (inSpaceHere && shipObj != nullptr)
    {
        double const distance = Distance(position, shipObj->GetPosition());
        if (distance > (double)s_MiningReportDistance)
        {
            ReportImpossible(sessionID, "mining", "asteroid %.0f m from the ship", distance);
            return false;
        }
    }

    // A lootable zone of the system near the position drops this loot. The client's count is
    // min + roll * (max - min) / detail scale with a detail scale of at least 0.5, so it lies
    // within min and 2 * max - min.
    for (Universe::IZone const* zone = Universe::FirstZone(systemID); zone != nullptr;
         zone = Universe::NextZone(zone))
    {
        CmnAsteroid::LootableZoneEntry const* const loot = zone->GetLootableInfo();
        if (loot == nullptr)
            continue;
        if (loot->DynamicLootContainerID.ID != lootID || loot->DynamicLootCommodityID.ID != secondaryLoot)
            continue;
        long long const minimum = loot->DynamicLootCountMin;
        long long const maximum = 2LL * loot->DynamicLootCountMax - loot->DynamicLootCountMin;
        if ((long long)quantity < minimum || (long long)quantity > maximum)
            continue;
        if (!zone->InZone(position, s_MiningReportDistance))
            continue;

        if (inSpaceHere)
        {
            std::set<unsigned int> munitions;
            double const rate = ship != nullptr ? ScanLaunchers(ship, munitions) : 0.0;
            MeasureRate(state->MiningTimes, rate, s_MiningRateMargin, sessionID, "mining_rate");
        }
        return true;
    }
    ReportImpossible(sessionID, "mining", "no lootable zone drops loot %s / %s x%u near the position",
                     FormatLogID(lootID), FormatLogID(secondaryLoot), quantity);
    return false;
}

bool AcceptObjUpdate(SPObjUpdateInfo const& info, CSrvGameObject* obj, unsigned int sessionID)
{
    if (SinglePlayer())
        return true;
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return false;
    PlayerData& player = g_Players[sessionID];

    // The stock client sends the position of its own ship only.
    CObject const* const cobj = obj->Cobj();
    unsigned int const owner = OwnerOf(obj, 0);
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_SHIP) || owner != sessionID)
    {
        ReportImpossible(sessionID, "obj_update", "object %s of player %u", FormatLogID(info.ObjectID), owner);
        return false;
    }
    Quaternion const& q = info.Orientation;
    double const lengthSq = (double)q.w * q.w + (double)q.x * q.x + (double)q.y * q.y + (double)q.z * q.z;
    if (!IsFinite(info.Position) || !std::isfinite(info.Timestamp) || !std::isfinite(lengthSq) ||
        lengthSq < MIN_QUATERNION_LENGTH_SQ || lengthSq > MAX_QUATERNION_LENGTH_SQ)
    {
        ReportImpossible(sessionID, "obj_update", "object %s, position or orientation not valid",
                         FormatLogID(info.ObjectID));
        return false;
    }

    // Speed and position jumps, against cruise speed. Not in a trade lane, nor in the seconds
    // after a launch, a lane, a jump or a landing.
    bool const settled = LocationSettled(*state, player);
    double const now = Now();
    double const bound = (double)EngineEquipConsts::g_CruisingSpeed;

    // The first report near the target of an admin teleport starts the measure again, so the
    // jump is not logged. Reports from before the jump are measured as usual; after
    // LOCATION_GRACE seconds without the arrival the expectation is dropped.
    if (state->TeleportPending)
    {
        double const elapsed = now - state->TeleportAt;
        double const reach = bound * elapsed * (1.0 + s_TeleportMargin / 100.0) + TELEPORT_SLACK;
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
    double const time = info.Timestamp;
    if (!state->Motion.empty())
    {
        double const dt = time - state->Motion.back().Time;
        // The client's clock starts again with every ship; a pause starts the measure again.
        if (!(dt > 0.0) || dt > RATE_WINDOW)
            state->Motion.clear();
    }
    if (!state->Motion.empty())
    {
        MotionSample const& last = state->Motion.back();
        double const dt = time - last.Time;
        double const step = Distance(info.Position, last.Position);
        double const allowed = bound * dt * (1.0 + s_TeleportMargin / 100.0) + TELEPORT_SLACK;
        if (step > allowed)
            ReportMeasured(sessionID, "teleport", "%.0f m in %.2f s, %.0f m allowed", step, dt, allowed);
        // A report too soon after the kept one is measured but not kept.
        if (dt < MIN_SAMPLE_STEP)
            return true;
    }
    MotionSample sample;
    sample.Time = time;
    sample.Position = info.Position;
    state->Motion.push_back(sample);
    if (state->Motion.size() > MAX_MOTION_SAMPLES)
        state->Motion.pop_front();
    // The oldest sample kept is the newest one at least SPEED_WINDOW old.
    while (state->Motion.size() > 2 && time - state->Motion[1].Time >= SPEED_WINDOW)
        state->Motion.pop_front();
    MotionSample const& first = state->Motion.front();
    double const span = time - first.Time;
    if (span >= SPEED_WINDOW)
    {
        double const speed = Distance(info.Position, first.Position) / span;
        double const allowed = bound * (1.0 + s_SpeedMargin / 100.0);
        if (speed > allowed)
            ReportMeasured(sessionID, "speed", "%.0f m/s over %.1f s, %.0f m/s allowed", speed, span, allowed);
    }
    return true;
}

unsigned int QueuedDockBase(unsigned int baseID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID))
        return 0;
    PlayerData& player = g_Players[sessionID];
    unsigned int const shipID = player.ShipObjectID;
    CStarSystem* const system =
        (shipID & FLIDMaker::ID_VALUE_MASK) != 0 ? SysDB_LookupSystem(player.SystemID) : nullptr;
    if (system != nullptr)
    {
        // The dock queue of a solar holds the ship from the dock request until it lands; the
        // server lands it once it is inside the docking sphere.
        std::list<CSrvGameObject*> solars;
        system->CollectDockableSolars(solars, 0);
        for (std::list<CSrvGameObject*>::const_iterator it = solars.begin(); it != solars.end(); ++it)
        {
            CSrvEqObj const* const solar = static_cast<CSrvEqObj const*>(*it);
            if (!solar->IsShipReadyToLand(shipID))
                continue;
            CEqObj const* const eqobj = solar->Ceqobj();
            if (eqobj == nullptr)
                continue;
            unsigned int const target = eqobj->GetDockTarget();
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
    unsigned int const sender = Sender();
    if (sender == 0)
        return;
    PlayerData& player = g_Players[sender];
    if (IsRecentShip(s_Sessions[sender], player, shipID))
        return;
    ReportObserved(sender, "hail", "ship %u, the sender's ship is %u", shipID, player.ShipObjectID);
}

void ObserveCompletion(char const* check, unsigned int objectID)
{
    unsigned int const sender = Sender();
    if (sender == 0)
        return;
    PlayerData& player = g_Players[sender];
    if (objectID == player.ShipObjectID)
        return;
    // The client completes the launches and jumps of every ship it shows, all in its system;
    // shortly after the server moved the player, they may come from the old one.
    if (!LocationSettled(s_Sessions[sender], player))
        return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objectID, obj, system) || system == nullptr)
        return;
    unsigned int const systemID = system->GetSystemInfo()->NicknameID;
    if (systemID != player.SystemID)
        ReportObserved(sender, check, "object %s in system %s, the sender is in system %s",
                       FormatLogID(objectID), FormatLogID(systemID), FormatLogID(player.SystemID));
}

void ObserveCommComplete(unsigned int speakerID, unsigned int listenerID)
{
    unsigned int const sender = Sender();
    if (sender == 0)
        return;
    PlayerData& player = g_Players[sender];
    SessionState& state = s_Sessions[sender];
    if (IsRecentShip(state, player, speakerID) || IsRecentShip(state, player, listenerID))
        return;
    ReportObserved(sender, "comm_complete", "speaker %s, listener %s, the sender's ship is %u",
                   FormatLogID(speakerID), FormatLogID(listenerID), player.ShipObjectID);
}

void ObserveHullStatus(unsigned int sessionID, float oldHealth, float newHealth)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    if (!(newHealth > oldHealth + REPAIR_HEALTH_TOLERANCE))
        return;
    // A repair or a ship purchase sends its cash request first, whatever the amount.
    if (Now() - state->LastPaymentAt <= REPAIR_PAYMENT_WINDOW)
        return;
    ReportObserved(sessionID, "repair", "hull %.3f to %.3f with no cash request", (double)oldHealth,
                   (double)newHealth);
}

void MeasureTradeDistance(unsigned int sessionID, CSrvGameObject* ownShip, CSrvGameObject* partnerShip)
{
    if (SinglePlayer() || ownShip == nullptr || partnerShip == nullptr)
        return;
    CObject const* const own = ownShip->Cobj();
    CObject const* const partner = partnerShip->Cobj();
    if (own == nullptr || partner == nullptr)
        return;
    double const distance = Distance(own->GetPosition(), partner->GetPosition());
    double const allowed = TRADE_DISTANCE * (1.0 + s_TradeDistanceMargin / 100.0);
    if (distance > allowed)
        ReportMeasured(sessionID, "trade_distance", "ships %.0f m apart, %.0f m allowed", distance, allowed);
}

void ReportDetector(PlayerData const& player, char const* reason, long long surplus)
{
    // The archetypes the player has more of than at base entry.
    std::map<unsigned int, long long> counts;
    for (std::list<EquipDesc>::const_iterator it = player.Equipment.begin(); it != player.Equipment.end(); ++it)
        counts[it->ArchID] += it->Count;
    for (std::list<EquipDesc>::const_iterator it = player.EquipSnapshot.begin(); it != player.EquipSnapshot.end();
         ++it)
        counts[it->ArchID] -= it->Count;
    std::string items;
    for (std::map<unsigned int, long long>::const_iterator it = counts.begin(); it != counts.end(); ++it)
    {
        if (it->second <= 0)
            continue;
        char item[40];
        snprintf(item, sizeof(item), "%s%u x%lld", items.empty() ? "" : ", ", it->first, it->second);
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
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return 0;
    long long total = 0;
    for (std::map<unsigned int, unsigned int>::const_iterator it = state->VisitPackages.begin();
         it != state->VisitPackages.end(); ++it)
    {
        CGoodInfo const* const package = GoodList::FindByID(it->first);
        if (package == nullptr)
            continue;
        for (std::vector<EquipDesc>::const_iterator addon = package->AddonLow.begin();
             addon != package->AddonLow.end(); ++addon)
        {
            if (addon->ArchID == archID && addon->Count > 0)
                total += (long long)addon->Count * (long long)it->second;
        }
    }
    return total > (long long)INT_MAX ? INT_MAX : (int)total;
}

void OnGoodBuy(GFGoodBuyInfo const& info, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    PlayerData& player = g_Players[sessionID];
    DropSale(*state, sessionID, "a purchase followed");

    // The ammo of a package just paid for, bought right after the cash request: its count
    // limits the count to be charged.
    if (state->Ammo.Active && !state->Ammo.Bought && info.GoodID == state->Ammo.GoodID &&
        info.BaseID == state->Ammo.BaseID && Now() - state->Ammo.PaidAt <= AMMO_PURCHASE_WINDOW)
    {
        state->Ammo.Bought = true;
        if (info.Count < (unsigned int)state->Ammo.MaxCount)
            state->Ammo.MaxCount = (int)info.Count;
        state->Buy = PendingBuy();
        return;
    }
    state->Ammo = PendingAmmo();

    CGoodInfo const* const good = GoodList::FindByID(info.GoodID);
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
}

void OnGoodSell(GFGoodSellInfo const& info, unsigned int sessionID)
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
    PlayerData& player = g_Players[sessionID];
    PendingBuy const buy = state->Buy;
    state->Buy = PendingBuy();
    state->Ammo = PendingAmmo();
    DropSale(*state, sessionID, "another cash request followed");
    state->LastPaymentAt = Now();

    // The cash request right after a purchase the server can price: the unit price times the
    // count, as the client computes it. The ammo of a package is charged when it is added, at
    // the count added, so nothing is held: a sequence that stops before the ammo arrives has
    // paid for the launcher only.
    if (buy.Active && buy.Contained)
    {
        int price = 0;
        if (!ContainedUnitPrice(player, buy.BaseID, buy.GoodID, price))
            return true;
        long long const cost = (long long)price * (long long)buy.Count;
        if (cost > (long long)INT_MAX)
            return true;
        int const amount = -(int)cost;
        if (buy.Package)
        {
            CGoodInfo const* const good = GoodList::FindByID(buy.GoodID);
            unsigned int const ammoGood = Arch2Good(good->FreeAmmoArchID);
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

    // A gain is a sale's payment. The client sends GFGoodSell and the sold item's removal right
    // after it; the removal pays it (OnRemoveItem).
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
    PlayerData& player = g_Players[sessionID];
    PendingBuy const buy = state->Buy;
    state->Buy = PendingBuy();
    state->Ammo = PendingAmmo();
    DropSale(*state, sessionID, "a ship purchase followed");
    state->LastPaymentAt = Now();

    // The stock client sets its cash only when it buys a ship, right after the purchase of the
    // ship package at the player's base.
    CGoodInfo const* const package = buy.Active ? GoodList::FindByID(buy.GoodID) : nullptr;
    if (package == nullptr || package->Category != (unsigned)GOOD_CATEGORY_SHIP || buy.BaseID == 0 ||
        buy.BaseID != player.CurrentBase)
    {
        ReportImpossible(sessionID, "set_cash", "cash %d outside a ship purchase", cash);
        return false;
    }
    // The purchase is taken: its package's equipment has a source at this base until the
    // visit ends (PackageCountThisVisit).
    ++state->VisitPackages[package->ID];
    double const bound = (double)player.GetCash() + ShipTradeBound(player, *package);
    if ((double)cash <= bound)
        return true;
    int const capped = bound >= (double)INT_MAX ? INT_MAX : (int)bound;
    ReportObserved(sessionID, "set_cash", "claimed %d, capped at %d for ship package %s", cash, capped,
                   FormatLogID(buy.GoodID));
    cash = capped;
    return true;
}

void OnAddItem(unsigned int archID, int count, unsigned int sessionID)
{
    SessionState* const state = MultiplayerState(sessionID);
    if (state == nullptr)
        return;
    DropSale(*state, sessionID, "an item add followed");
    if (!state->Ammo.Active)
        return;
    PendingAmmo const ammo = state->Ammo;
    // The ammo's add follows its purchase at once; any other add ends the package.
    state->Ammo = PendingAmmo();
    if (!ammo.Bought)
        return;
    if (archID != ammo.ArchID || count <= 0)
        return;
    PlayerData& player = g_Players[sessionID];
    int price = 0;
    if (!ContainedUnitPrice(player, ammo.BaseID, ammo.GoodID, price))
        return;
    // Ammo beyond the purchase is added unpaid, as any item the client adds.
    int const charged = count < ammo.MaxCount ? count : ammo.MaxCount;
    long long const cost = (long long)price * (long long)charged;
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
    PendingSale const sale = state->Sale;
    state->Sale = PendingSale();
    PlayerData& player = g_Players[sessionID];
    player.AdjustCash(SaleAmount(player, sale, equipID, count, sessionID), false);
}
} // namespace AntiCheat
