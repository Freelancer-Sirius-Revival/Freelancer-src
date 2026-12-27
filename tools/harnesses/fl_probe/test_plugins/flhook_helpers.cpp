// fl_probe_flhook_helpers.dll: an FLHook plugin of the probe's tests (scenario
// mp_flhook_helpers.ini). The chat lines "/ht <part>" call FLHook's helpers for the player who
// sends them. Each part writes one line "HT <part>: <n> checks, <m> failed" to the log and one
// line "HT FAIL ..." per failed check.
//
// The runner builds it with FLHook's settings (build_test_plugin, chosen by the include of
// FLHook.hpp). The DLL links FLHook, so FLHook's licence (plugins/flhook/LICENSE) applies to it.

#include <FLHook.hpp>
#include <plugin.h>

#include "X86Math/X86Math.h"

#include <cmath>

#pragma comment(lib, "flhook_server.lib")
#pragma comment(lib, "Server.lib")
#pragma comment(lib, "Common.lib")
#pragma comment(lib, "X86Math.lib")

namespace
{
	ReturnCode s_ReturnCode = ReturnCode::Default;

	int s_Checks = 0;
	int s_Failed = 0;
	// The ship of the part "space", for the time after it.
	WorldObjectID s_OldShip = NO_OBJECT_ID;

	const ClientId ABSENT_CLIENT = (GameClientID)99;
	const std::wstring ABSENT_NAME = L"nobody at all";

	void Check(const std::string& name, bool ok, const std::string& got = "")
	{
		++s_Checks;
		if (ok)
			return;
		++s_Failed;
		Console::ConPrint(std::format("HT FAIL {} {}", name, got));
	}

	void Value(const std::string& name, double value)
	{
		Console::ConPrint(std::format("HT VALUE {} = {}", name, value));
	}

	template<typename T>
	void CheckError(const std::string& name, const cpp::result<T, Error>& result, Error expected)
	{
		if (result.has_error())
			Check(name, result.error() == expected, "error " + std::to_string(static_cast<int>(result.error())));
		else
			Check(name, false, "no error");
	}

	template<typename T>
	void CheckOk(const std::string& name, const cpp::result<T, Error>& result)
	{
		Check(name, result.has_value(), result.has_error() ? "error " + std::to_string(static_cast<int>(result.error())) : "");
	}

	template<typename T>
	std::string ValueText(T value)
	{
		if constexpr (std::is_enum_v<T>)
			return std::to_string(static_cast<uint>(value));
		else
			return std::to_string(value);
	}

	template<typename T, typename V>
	void CheckValue(const std::string& name, const cpp::result<T, Error>& result, V expected)
	{
		if (result.has_error())
			Check(name, false, "error " + std::to_string(static_cast<int>(result.error())));
		else
			Check(name, result.value() == static_cast<std::remove_cvref_t<T>>(expected), ValueText(result.value()));
	}

	bool Near(double value, double expected, double tolerance)
	{
		return std::abs(value - expected) <= tolerance;
	}

	int CountOf(ClientId client, GoodId goodId)
	{
		const ArchId archId = Good2Arch(goodId);
		int hold = 0;
		const auto cargo = Hk::Player::EnumCargo(client, hold);
		int count = 0;
		if (cargo.has_value())
		{
			for (const auto& item : cargo.value())
				count += item.iArchId == archId ? item.iCount : 0;
		}
		return count;
	}

	ushort ItemOf(ClientId client, GoodId goodId)
	{
		const ArchId archId = Good2Arch(goodId);
		int hold = 0;
		const auto cargo = Hk::Player::EnumCargo(client, hold);
		if (cargo.has_value())
		{
			for (const auto& item : cargo.value())
			{
				if (item.iArchId == archId)
					return static_cast<ushort>(item.iId);
			}
		}
		return 0;
	}

	// The fork's results, computed from its formulas for these rotations.
	void MathPart()
	{
		struct Row
		{
			const char* name;
			Matrix matrix;
			float quaternion[4];
			float euler[3];
		};
		const Row rows[] = {
		    {"none", Matrix(1, 0, 0, 0, 1, 0, 0, 0, 1), {1, 0, 0, 0}, {0, 0, 0}},
		    {"x 90", Matrix(1, 0, 0, 0, 0, -1, 0, 1, 0), {0.70711f, 0.70711f, 0, 0}, {90, 0, 0}},
		    {"y 90", Matrix(0, 0, 1, 0, 1, 0, -1, 0, 0), {0.70711f, 0, 0.70711f, 0}, {0, 90, 0}},
		    {"z 90", Matrix(0, -1, 0, 1, 0, 0, 0, 0, 1), {0.70711f, 0, 0, 0.70711f}, {0, 0, 90}},
		    {"30 40 50", Matrix(0.492404f, -0.456826f, 0.740843f, 0.586824f, 0.802872f, 0.10504f, -0.642788f, 0.383022f, 0.663414f),
		        {0.86004f, 0.0808f, 0.4022f, 0.30337f}, {30, 40, 50}},
		};
		for (const auto& row : rows)
		{
			const Quaternion q = Hk::Math::MatrixToQuaternion(row.matrix);
			Check(std::format("quaternion {}", row.name),
			    Near(q.w, row.quaternion[0], 1e-4) && Near(q.x, row.quaternion[1], 1e-4) && Near(q.y, row.quaternion[2], 1e-4) &&
			        Near(q.z, row.quaternion[3], 1e-4),
			    std::format("{} {} {} {}", q.w, q.x, q.y, q.z));
			const Quaternion game = ::MatrixToQuaternion(row.matrix);
			Check(std::format("game quaternion {}", row.name),
			    Near(q.w, game.w, 1e-4) && Near(q.x, game.x, 1e-4) && Near(q.y, game.y, 1e-4) && Near(q.z, game.z, 1e-4),
			    std::format("{} {} {} {}", game.w, game.x, game.y, game.z));
			const Vector e = Hk::Math::MatrixToEuler(row.matrix);
			// 90 degrees around y is the pole, where the other two angles are free.
			Check(std::format("euler {}", row.name),
			    Near(e.y, row.euler[1], 0.02) && (row.euler[1] == 90 || (Near(e.x, row.euler[0], 0.02) && Near(e.z, row.euler[2], 0.02))),
			    std::format("{} {} {}", e.x, e.y, e.z));
		}

		Check("degrees", Hk::Math::Degrees(std::numbers::pi_v<float> / 2) == 90.0f && Hk::Math::Degrees(-std::numbers::pi_v<float>) == 180.0f);
		Check("distance", Hk::Math::Distance3D({1, 2, 3}, {4, 6, 3}) == 5.0f);
		CheckError("distance of no ship", Hk::Math::Distance3DByShip(NO_OBJECT_ID, (WorldObjectID)12345), Error::InvalidShip);

		const auto li01 = static_cast<SystemId>(CreateID("li01"));
		const auto wide = Hk::Math::VectorToSectorCoord<std::wstring>(li01, {0, 0, 0});
		const auto narrow = Hk::Math::VectorToSectorCoord<std::string>(li01, {-1000000, 0, 1000000});
		Check("sector of the middle", wide == L"E-5", wstos(wide));
		Check("sector of a far point", narrow == "A-8", narrow);
	}

	void TypesPart()
	{
		const std::pair<const char*, EquipmentType> types[] = {
		    {"li_gun01_mark01", ET_GUN},
		    {"missile01_mark01", ET_MISSILE},
		    {"torpedo01_mark01", ET_TORPEDO},
		    {"cruise_disruptor01_mark01", ET_CD},
		    {"mine01_mark01", ET_MINE},
		    {"ge_s_cm_01", ET_CM},
		    {"tlr_shield_gen01", ET_SHIELDGEN},
		    {"ge_s_thruster_01", ET_THRUSTER},
		    {"ge_s_battery_01", ET_SHIELDBAT},
		    {"ge_s_repair_01", ET_NANOBOT},
		    {"missile01_mark01_ammo", ET_MUNITION},
		    {"ge_gf1_engine_01", ET_ENGINE},
		    {"ge_s_scanner_01", ET_SCANNER},
		    {"ge_s_tractor_01", ET_TRACTOR},
		    {"smallwhite", ET_LIGHT},
		    {"ge_fighter_power01", ET_OTHER},
		};
		for (const auto& [name, expected] : types)
		{
			auto* eq = Archetype::GetEquipment(static_cast<ArchId>(CreateID(name)));
			const auto type = Hk::Client::GetEqType(eq);
			Check(std::format("type of {}", name), eq && type == expected, std::to_string(type));
		}
		Check("type of nothing", Hk::Client::GetEqType(nullptr) == ET_OTHER);
	}

	// A client who is not connected and a name that no character has.
	void AbsentPart()
	{
		using namespace Hk::Player;
		int hold = 0;
		CheckError("absent GetCash", GetCash(ABSENT_CLIENT), Error::InvalidClientId);
		CheckError("absent AddCash", AddCash(ABSENT_CLIENT, 10), Error::InvalidClientId);
		CheckError("absent RemoveCash", RemoveCash(ABSENT_CLIENT, 10), Error::InvalidClientId);
		CheckError("absent EnumCargo", EnumCargo(ABSENT_CLIENT, hold), Error::PlayerNotLoggedIn);
		CheckError("absent AddCargo", AddCargo(ABSENT_CLIENT, L"commodity_gold", 1, false), Error::PlayerNotLoggedIn);
		CheckError("absent RemoveCargo", RemoveCargo(ABSENT_CLIENT, 34, 1), Error::PlayerNotLoggedIn);
		CheckError("absent AddEquip", AddEquip(ABSENT_CLIENT, static_cast<GoodId>(CreateID("co_gun01_mark01")), "HpWeapon03"), Error::CharacterNotSelected);
		CheckError("absent SetEquip", SetEquip(ABSENT_CLIENT, {}), Error::CharacterNotSelected);
		CheckError("absent GetRep", GetRep(ABSENT_CLIENT, L"li_n_grp"), Error::PlayerNotLoggedIn);
		CheckError("absent SetRep", SetRep(ABSENT_CLIENT, L"li_n_grp", 0.5f), Error::PlayerNotLoggedIn);
		CheckError("absent ResetRep", ResetRep(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetRank", GetRank(ABSENT_CLIENT), Error::InvalidClientId);
		CheckError("absent GetTarget", GetTarget(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetTargetClientID", GetTargetClientID(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetCurrentBase", GetCurrentBase(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetShip", GetShip(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetShipID", GetShipID(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetSystem", GetSystem(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent GetGroupID", GetGroupID(ABSENT_CLIENT), Error::InvalidClientId);
		CheckError("absent GetGroupMembers", GetGroupMembers(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent AddToGroup", AddToGroup(ABSENT_CLIENT, static_cast<PlayerGroupID>(1)), Error::InvalidClientId);
		CheckError("absent MarkObj", MarkObj(ABSENT_CLIENT, (WorldObjectID)1, 1), Error::PlayerNotLoggedIn);
		CheckError("absent GetPvpKills", GetPvpKills(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent IncrementPvpKills", IncrementPvpKills(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent Beam", Beam(ABSENT_CLIENT, L"li01_02_base"), Error::PlayerNotLoggedIn);
		CheckError("absent Kill", Kill(ABSENT_CLIENT), Error::PlayerNotLoggedIn);
		CheckError("absent InstantDock", InstantDock(ABSENT_CLIENT, (WorldObjectID)1), Error::PlayerNotLoggedIn);
		CheckError("absent SendBestPath", SendBestPath(ABSENT_CLIENT, static_cast<SystemId>(1), {}, static_cast<SystemId>(1), {}), Error::PlayerNotLoggedIn);
		Check("absent IsInRange", !IsInRange(ABSENT_CLIENT, 1e9f));
		RelocateClient(ABSENT_CLIENT, {}, Matrix(1, 0, 0, 0, 1, 0, 0, 0, 1));
		CheckError("absent PlaySoundEffect", Hk::Client::PlaySoundEffect(ABSENT_CLIENT, 1), Error::PlayerNotLoggedIn);

		CheckError("wrong name GetShip", GetShip(ABSENT_NAME), Error::PlayerNotLoggedIn);
		CheckError("wrong name Kill", Kill(ABSENT_NAME), Error::PlayerNotLoggedIn);
		CheckError("wrong name AddCargo", AddCargo(ABSENT_NAME, L"commodity_gold", 1, false), Error::PlayerNotLoggedIn);
		// The character file decides here.
		Check("wrong name GetCash", GetCash(ABSENT_NAME).has_error());
		Check("wrong name AddCash", AddCash(ABSENT_NAME, 10).has_error());
		Check("wrong name GetRank", GetRank(ABSENT_NAME).has_error());
		Check("wrong name GetShipValue", GetShipValue(ABSENT_NAME).has_error());
	}

	void SolarPart(ClientId client)
	{
		const BaseId base = static_cast<BaseId>(CreateID("li01_01_base"));
		const auto byName = Hk::Solar::GetBaseByWildcard(L"planet manhattan");
		// A base of the story has the same name.
		Check("base by name", byName.has_value() && byName.value()->NicknameID == base);
		const auto byPart = Hk::Solar::GetBaseByWildcard(L"MANHATT");
		Check("base by a part of the name", byPart.has_value() && byPart.value()->NicknameID == base);
		const auto byNickname = Hk::Solar::GetBaseByWildcard(L"Li01_01_Base");
		Check("base by nickname", byNickname.has_value() && byNickname.value()->NicknameID == base);
		CheckError("base of no name", Hk::Solar::GetBaseByWildcard(L"no such base"), Error::InvalidBase);

		const auto nickname = Hk::Client::GetBaseNickByID(base);
		Check("base nickname", nickname.has_value() && ToLower(nickname.value()) == L"li01_01_base");
		CheckError("nickname of no base", Hk::Client::GetBaseNickByID(static_cast<BaseId>(12345)), Error::InvalidBase);
		const auto system = Hk::Client::GetPlayerSystem(client);
		Check("system nickname", system.has_value() && ToLower(system.value()) == L"li01");
		CheckError("nickname of no system", Hk::Client::GetSystemNickByID(static_cast<SystemId>(12345)), Error::InvalidSystem);
		Check("system of the player", ToLower(Hk::Player::GetPlayerSystemS(client)) == "li01");
		CheckValue("system by nickname", Hk::Player::GetSystemByNickname(L"li01"), CreateID("li01"));
		CheckError("system of no nickname", Hk::Player::GetSystemByNickname("no_such_system"), Error::InvalidSystem);

		const auto affiliation = Hk::Solar::GetAffiliation(static_cast<uint>(base));
		ReputationGroupID police = NO_AFFILIATION;
		pub::Reputation::GetReputationGroup(police, "li_p_grp");
		CheckValue("affiliation of a base", affiliation, police);
		CheckValue("affiliation of its object", Hk::Solar::GetAffiliation((uint)Universe::GetBase(base)->SpaceObjectID), police);
		CheckError("affiliation of nothing", Hk::Solar::GetAffiliation(12345), Error::InvalidBase);

		const auto price = Hk::Solar::GetCommodityPrice(base, static_cast<GoodId>(CreateID("commodity_food")));
		Check("price of food", price.has_value() && price.value() > 0.0f);
		CheckError("price of nothing", Hk::Solar::GetCommodityPrice(base, static_cast<GoodId>(12345)), Error::InvalidGood);
		CheckError("price at no base", Hk::Solar::GetCommodityPrice(static_cast<BaseId>(12345), static_cast<GoodId>(CreateID("commodity_food"))), Error::InvalidBase);

		const auto health = Hk::Admin::GetBaseStatus(L"li01_03_base");
		Check("base health", health.has_value() && health.value().maxHealth > 0.0f);
		CheckError("health of no base", Hk::Admin::GetBaseStatus(L"no_such_base"), Error::InvalidBaseName);
	}

	// The player is on Planet Manhattan with 2000 credits.
	void BasePart(ClientId client)
	{
		using namespace Hk::Player;
		const std::wstring name = Players.GetActiveCharacterName(client);

		// Money. The amounts make the client show 2500, 1800, 0 and 12000.
		CheckValue("cash", GetCash(client), 2000);
		CheckOk("AddCash", AddCash(client, 500));
		CheckValue("cash by name", GetCash(name), 2500);
		CheckOk("RemoveCash", RemoveCash(name, 700));
		CheckValue("cash by id text", GetCash(L"id " + std::to_wstring((uint)client)), 1800);
		CheckOk("RemoveCash of too much", RemoveCash(client, 5000));
		CheckValue("cash is not negative", GetCash(client), 0);
		CheckOk("AddCash by name", AddCash(name, 12000));

		// Cargo that the base does not sell.
		const auto gold = static_cast<GoodId>(CreateID("commodity_cardamine"));
		std::list<TradeGoodID> goods;
		Hk::Client::GetItemsForSale(static_cast<BaseId>(CreateID("li01_01_base")), goods);
		Check("goods for sale", goods.size() > 20, std::to_string(goods.size()));
		Check("food is for sale", std::ranges::find(goods, static_cast<GoodId>(CreateID("commodity_food"))) != goods.end());
		Check("cardamine is not for sale", std::ranges::find(goods, gold) == goods.end());

		int hold = 0;
		int holdAfter = 0;
		const auto items = EnumCargo(client, hold);
		Check("items", items.has_value() && items.value().size() == 18, std::to_string(items.has_value() ? items.value().size() : 0));
		CheckOk("AddCargo", AddCargo(client, L"commodity_cardamine", 3, false));
		CheckOk("AddCargo by id", AddCargo(name, gold, 2, false));
		Check("cargo count", CountOf(client, gold) == 5, std::to_string(CountOf(client, gold)));
		EnumCargo(client, holdAfter);
		Check("free space", hold - holdAfter == 5, std::format("{} then {}", hold, holdAfter));
		CheckOk("RemoveCargo", RemoveCargo(client, ItemOf(client, gold), 1));
		Check("cargo left", CountOf(client, gold) == 4, std::to_string(CountOf(client, gold)));
		CheckError("too much cargo", AddCargo(client, gold, 1000, false), Error::NotEnoughCargoSpace);
		CheckError("AddCargo of nothing", AddCargo(client, static_cast<GoodId>(12345), 1, false), Error::InvalidGood);
		CheckError("AddCargo of no name", AddCargo(client, L"no_such_good", 1, false), Error::InvalidGood);
		CheckOk("AddCargo joins the mission flag", AddCargo(client, gold, 1, true));
		Check("cargo with the flag", CountOf(client, gold) == 5, std::to_string(CountOf(client, gold)));
		CheckOk("AddCargo without the flag", AddCargo(client, gold, 1, false));
		Check("cargo without the flag", CountOf(client, gold) == 6, std::to_string(CountOf(client, gold)));
		CheckOk("AddCargo of the ship's ammunition", AddCargo(client, static_cast<GoodId>(CreateID("ge_s_repair_01")), 2, false));

		// A gun that the base does not sell.
		const auto gun = static_cast<GoodId>(CreateID("co_gun01_mark01"));
		Check("the gun is not for sale", std::ranges::find(goods, gun) == goods.end());
		CheckOk("AddEquip", AddEquip(client, gun, "HpWeapon03"));
		Check("gun on board", CountOf(client, gun) == 1);
		CheckError("AddEquip of nothing", AddEquip(client, static_cast<GoodId>(12345), "HpWeapon03"), Error::InvalidGood);
		CheckOk("SetEquip", SetEquip(client, st6::list<EquipDesc>(Players[client].Equipment.GetItems())));
		Check("gun after SetEquip", CountOf(client, gun) == 1);

		// Reputation, rank, value and kills.
		CheckOk("SetRep", SetRep(client, L"li_n_grp", 0.5f));
		const auto rep = GetRep(client, L"li_n_grp");
		Check("rep", rep.has_value() && Near(rep.value(), 0.5, 0.001), std::to_string(rep.has_value() ? rep.value() : -9));
		ReputationGroupID group = NO_AFFILIATION;
		pub::Reputation::GetReputationGroup(group, "li_n_grp");
		CheckOk("rep by group id", GetRep(name, group));
		CheckError("SetRep of no group", SetRep(client, L"no_such_grp", 0.5f), Error::InvalidRepGroup);
		CheckError("GetRep of no group", GetRep(client, L"no_such_grp"), Error::InvalidRepGroup);
		CheckOk("ResetRep", ResetRep(client));
		const auto resetRep = GetRep(client, group);
		Check("rep of a new character", resetRep.has_value() && Near(resetRep.value(), 0.91, 0.001), std::to_string(resetRep.has_value() ? resetRep.value() : -9));

		const auto rank = GetRank(client);
		CheckOk("rank", rank);
		Value("rank", rank.has_value() ? rank.value() : -1);

		const auto value = GetShipValue(client);
		CheckOk("ship value", value);
		AddCash(client, 1000);
		CheckValue("ship value with more money", GetShipValue(name), (value.has_value() ? value.value() : 0) + 1000);
		RemoveCash(client, 1000);
		Value("ship value", value.has_value() ? value.value() : 0);
		Value("value of the server's cheat test", Players[client].TotalEarned);

		CheckOk("SetPvpKills", SetPvpKills(client, 3));
		CheckValue("IncrementPvpKills", IncrementPvpKills(client), 4);
		CheckValue("GetPvpKills", GetPvpKills(name), 4);
		CheckOk("PvP kills back", SetPvpKills(client, 0));

		// Nobody is in space here.
		CheckValue("GetCurrentBase", GetCurrentBase(client), CreateID("li01_01_base"));
		CheckValue("GetShipID", GetShipID(client), 2151746432u); // ship_archetype of the scenario's character
		CheckError("GetShip on a base", GetShip(client), Error::PlayerNotInSpace);
		CheckError("GetTarget on a base", GetTarget(client), Error::PlayerNotInSpace);
		CheckError("Kill on a base", Kill(client), Error::PlayerNotInSpace);
		CheckError("Beam on a base", Beam(client, L"li01_02_base"), Error::PlayerNotInSpace);
		CheckError("location on a base", Hk::Solar::GetLocation((uint)client, IdType::Client), Error::PlayerNotInSpace);
		CheckError("client of ship 0", Hk::Client::GetClientIdByShip(NO_OBJECT_ID), Error::InvalidShip);
		Check("IsInRange on a base", !IsInRange(client, 1e9f));

		CheckValue("group", GetGroupID(client), NO_PLAYER_GROUP_ID);
		CheckError("AddToGroup of no group", AddToGroup(client, static_cast<PlayerGroupID>(4711)), Error::InvalidGroupId);
		const auto members = GetGroupMembers(client);
		Check("group members", members.has_value() && members.value().size() == 1 && members.value()[0].character == name);
		CheckOk("PlaySoundEffect", Hk::Client::PlaySoundEffect(client, CreateID("ui_receive_money")));
	}

	// The player has launched. Something without a player is his target.
	void SpacePart(ClientId client)
	{
		using namespace Hk::Player;
		const auto ship = GetShip(client);
		CheckOk("GetShip", ship);
		if (ship.has_error())
			return;
		s_OldShip = ship.value();

		CheckValue("client of the ship", Hk::Client::GetClientIdByShip(ship.value()), client);
		CheckError("GetCurrentBase in space", GetCurrentBase(client), Error::PlayerNotDocked);
		CheckOk("GetTarget", GetTarget(client));
		CheckError("GetTargetClientID of an object", GetTargetClientID(client), Error::TargetIsNotPlayer);

		const auto byClient = Hk::Solar::GetLocation((uint)client, IdType::Client);
		const auto byShip = Hk::Solar::GetLocation((uint)ship.value(), IdType::Ship);
		Check("location", byClient.has_value() && byShip.has_value() && Hk::Math::Distance3D(byClient.value().first, byShip.value().first) == 0.0f);
		CheckError("location of a wrong kind", Hk::Solar::GetLocation((uint)client, IdType::Arch), Error::InvalidIdType);
		CheckValue("system of the ship", Hk::Solar::GetSystemBySpaceId(ship.value()), CreateID("li01"));
		CheckError("system of nothing", Hk::Solar::GetSystemBySpaceId((WorldObjectID)12345), Error::InvalidSystem);
		const auto mass = Hk::Solar::GetMass(ship.value());
		Check("mass", mass.has_value() && mass.value() > 0.0f);
		CheckOk("motion", Hk::Solar::GetMotion(ship.value()));
		CheckValue("type", Hk::Solar::GetType(ship.value()), OBJ_FIGHTER);
		CheckError("mass of nothing", Hk::Solar::GetMass((WorldObjectID)12345), Error::InvalidSpaceObjId);
		CheckValue("distance to itself", Hk::Math::Distance3DByShip(ship.value(), ship.value()), 0);
		Check("IsInRange without others", !IsInRange(client, 1e9f));
		Check("engine state", Hk::Client::GetEngineState(client) == ES_ENGINE || Hk::Client::GetEngineState(client) == ES_KILLED);

		// The gold and the gun of the part "base" went through the server's test at the launch.
		const auto gold = static_cast<GoodId>(CreateID("commodity_cardamine"));
		Check("cargo after the launch", CountOf(client, gold) == 6, std::to_string(CountOf(client, gold)));
		CheckOk("AddCargo in space", AddCargo(client, gold, 2, false));
		Check("cargo in space", CountOf(client, gold) == 8, std::to_string(CountOf(client, gold)));
		CheckOk("RemoveCargo in space", RemoveCargo(client, ItemOf(client, gold), 1));
		Check("cargo left in space", CountOf(client, gold) == 7, std::to_string(CountOf(client, gold)));
		CheckError("AddEquip in space", AddEquip(client, static_cast<GoodId>(CreateID("co_gun01_mark01")), "HpWeapon04"), Error::PlayerNotDocked);
		CheckError("SetEquip in space", SetEquip(client, {}), Error::PlayerNotDocked);

		const auto target = GetTarget(client);
		CheckOk("MarkObj", MarkObj(client, target.has_value() ? target.value() : NO_OBJECT_ID, 1));
		CheckOk("unmark", MarkObj(client, target.has_value() ? target.value() : NO_OBJECT_ID, 0));
		CheckError("MarkObj of nothing", MarkObj(client, (WorldObjectID)12345, 1), Error::InvalidSpaceObjId);
		CheckOk("SendBestPath", SendBestPath(client, static_cast<SystemId>(CreateID("li01")), byShip.value().first, static_cast<SystemId>(CreateID("li02")), {0, 0, 0}));

		CheckError("InstantDock at nothing", InstantDock(client, (WorldObjectID)12345), Error::PlayerNotInSpace);
		CheckError("Beam to no name", Beam(client, L"no_such_base"), Error::InvalidBaseName);
		CheckError("Beam to no base", Beam(client, static_cast<BaseId>(12345)), Error::InvalidBase);
		CheckError("Beam to a forbidden base", Beam(client, L"li01_15_base"), Error::InvalidBaseName);
		CheckError("Beam to a base in brackets", Beam(client, L"br_m_hydrocarbon_miner"), Error::InvalidBaseName);

		Vector position = byShip.value().first;
		position.y += 2000.0f;
		RelocateClient(client, position, byShip.value().second);
		const auto moved = Hk::Solar::GetLocation((uint)client, IdType::Client);
		Check("RelocateClient", moved.has_value() && Hk::Math::Distance3D(moved.value().first, position) < 50.0f);
	}

	// Some time after RelocateClient: the client kept the new place.
	void MovedPart(ClientId client)
	{
		const auto location = Hk::Solar::GetLocation((uint)client, IdType::Client);
		const auto* manhattan = Universe::GetBase(static_cast<BaseId>(CreateID("li01_01_base")));
		const auto planet = Hk::Solar::GetLocation((uint)manhattan->SpaceObjectID, IdType::Solar);
		Check("place after the move", location.has_value() && planet.has_value());
		if (location.has_value() && planet.has_value())
			Check("height after the move", location.value().first.y - planet.value().first.y > 1500.0f, std::to_string(location.value().first.y));
	}

	// The first ship without a player becomes the target.
	void NpcPart(ClientId client)
	{
		const auto ship = Hk::Player::GetShip(client);
		CheckOk("ship", ship);
		WorldObjectID npc = NO_OBJECT_ID;
		for (uint id = 1; id < 5000 && npc == NO_OBJECT_ID; id++)
		{
			uint type = 0;
			if (ship.has_value() && (WorldObjectID)id != ship.value() && pub::SpaceObj::GetType((WorldObjectID)id, type) == 0 && (type & (OBJ_FIGHTER | OBJ_FREIGHTER)))
				npc = (WorldObjectID)id;
		}
		Value("NPC ship", (uint)npc);
		Check("an NPC ship", npc != NO_OBJECT_ID);
		if (npc == NO_OBJECT_ID || ship.has_error())
			return;

		g_Server.SetTarget(client, SetTargetInfo {ship.value(), 0, npc, 0});
		CheckValue("GetTarget of an NPC", Hk::Player::GetTarget(client), npc);
		CheckError("GetTargetClientID of an NPC", Hk::Player::GetTargetClientID(client), Error::TargetIsNotPlayer);
		CheckError("client of an NPC", Hk::Client::GetClientIdByShip(npc), Error::InvalidShip);
		CheckOk("location of an NPC", Hk::Solar::GetLocation((uint)npc, IdType::Ship));
		CheckOk("distance to an NPC", Hk::Math::Distance3DByShip(ship.value(), npc));
		CheckOk("MarkObj of an NPC", Hk::Player::MarkObj(client, npc, 1));
	}

	void DockPart(ClientId client)
	{
		CheckError("InstantDock at the planet", Hk::Player::InstantDock(client, (WorldObjectID)CreateID("li01_01")), Error::InvalidSpaceObjId);
		CheckOk("InstantDock at the docking ring", Hk::Player::InstantDock(client, (WorldObjectID)CreateID("dock_ring_li01_01")));
	}

	void BeamPart(ClientId client, const wchar_t* base)
	{
		CheckOk("Beam", Hk::Player::Beam(client, base));
	}

	// On the base after a beam or a dock.
	void LandedPart(ClientId client, const char* base, const char* system)
	{
		using namespace Hk::Player;
		CheckValue("base after the arrival", GetCurrentBase(client), CreateID(base));
		CheckValue("system after the arrival", GetSystem(client), CreateID(system));
		CheckError("ship after the arrival", GetShip(client), Error::PlayerNotInSpace);
		CheckError("client of the old ship", Hk::Client::GetClientIdByShip(s_OldShip), Error::InvalidShip);
		CheckError("location of the old ship", Hk::Solar::GetLocation((uint)s_OldShip, IdType::Ship), Error::InvalidSpaceObjId);
		CheckError("distance to the old ship", Hk::Math::Distance3DByShip(s_OldShip, s_OldShip), Error::InvalidShip);
		CheckOk("AddCargo after the arrival", AddCargo(client, L"commodity_cardamine", 1, false));
	}

	void KillPart(ClientId client)
	{
		const auto ship = Hk::Player::GetShip(client);
		CheckOk("ship before the kill", ship);
		CheckValue("system before the kill", Hk::Solar::GetSystemBySpaceId(ship.has_value() ? ship.value() : NO_OBJECT_ID), CreateID("li02"));
		CheckOk("Kill", Hk::Player::Kill(client));
	}

	void UserCmdHelperTest(ClientId& client, const std::wstring& param)
	{
		s_Checks = 0;
		s_Failed = 0;
		const std::wstring part = Trim(param);
		if (part == L"base")
		{
			MathPart();
			TypesPart();
			AbsentPart();
			SolarPart(client);
			BasePart(client);
		}
		else if (part == L"lesscash")
			CheckOk("RemoveCash", Hk::Player::RemoveCash(client, 2000));
		else if (part == L"space")
			SpacePart(client);
		else if (part == L"moved")
			MovedPart(client);
		else if (part == L"npc")
			NpcPart(client);
		else if (part == L"dock")
			DockPart(client);
		else if (part == L"docked")
			LandedPart(client, "li01_01_base", "li01");
		else if (part == L"beam1")
			BeamPart(client, L"li01_02_base");
		else if (part == L"landed1")
			LandedPart(client, "li01_02_base", "li01");
		else if (part == L"beam2")
			BeamPart(client, L"li02_01_base");
		else if (part == L"landed2")
			LandedPart(client, "li02_01_base", "li02");
		else if (part == L"kill")
			KillPart(client);
		else
			Check("part", false, wstos(part));
		Console::ConPrint(std::format("HT {}: {} checks, {} failed", wstos(part), s_Checks, s_Failed));
	}

	const std::vector commands = {{
	    CreateUserCommand(L"/ht", L"<part>", UserCmdHelperTest, L"Tests FLHook's helpers."),
	}};
} // namespace

DefaultDllMain();

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("fl_probe helper test");
	pi->shortName("helper_test");
	pi->mayUnload(true);
	pi->commands(&commands);
	pi->returnCode(&s_ReturnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
}
