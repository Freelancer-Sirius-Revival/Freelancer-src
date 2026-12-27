#include "Global.hpp"

namespace Hk::Solar
{
	cpp::result<const SystemId, Error> GetSystemBySpaceId(WorldObjectID spaceObjId)
	{
		StarSystemID system = NO_SYSTEM_ID;
		pub::SpaceObj::GetSystem(spaceObjId, system);
		if (system == NO_SYSTEM_ID)
			return cpp::fail(Error::InvalidSystem);

		return system;
	}

	cpp::result<std::pair<Vector, Matrix>, Error> GetLocation(uint id, IdType type)
	{
		switch (type)
		{
			case IdType::Client: {
				WorldObjectID ship = NO_OBJECT_ID;
				pub::Player::GetShip((GameClientID)id, ship);
				if (ship == NO_OBJECT_ID)
					return cpp::fail(Error::PlayerNotInSpace);
				id = (uint)ship;
			}
			[[fallthrough]];
			case IdType::Solar: {
				Vector pos;
				Matrix rot;
				if (pub::SpaceObj::GetLocation((WorldObjectID)id, pos, rot) != 0)
					return cpp::fail(Error::InvalidSpaceObjId);
				return std::make_pair(pos, rot);
			}
			default:
				return cpp::fail(Error::InvalidIdType);
		}
	}

	cpp::result<float, Error> GetMass(WorldObjectID spaceObjId)
	{
		StarSystemID system = NO_SYSTEM_ID;
		pub::SpaceObj::GetSystem(spaceObjId, system);
		if (system == NO_SYSTEM_ID)
		{
			return cpp::fail(Error::InvalidSpaceObjId);
		}
		float mass = 0.0f;
		pub::SpaceObj::GetMass(spaceObjId, mass);

		return mass;
	}

	cpp::result<std::pair<Vector, Vector>, Error> GetMotion(WorldObjectID spaceObjId)
	{
		StarSystemID system = NO_SYSTEM_ID;
		pub::SpaceObj::GetSystem(spaceObjId, system);
		if (system == NO_SYSTEM_ID)
		{
			return cpp::fail(Error::InvalidSpaceObjId);
		}
		Vector v1;
		Vector v2;
		pub::SpaceObj::GetMotion(spaceObjId, v1, v2);
		return std::make_pair(v1, v2);
	}

	cpp::result<uint, Error> GetType(WorldObjectID spaceObjId)
	{
		StarSystemID system = NO_SYSTEM_ID;
		pub::SpaceObj::GetSystem(spaceObjId, system);
		if (system == NO_SYSTEM_ID)
		{
			return cpp::fail(Error::InvalidSpaceObjId);
		}
		uint type;
		pub::SpaceObj::GetType(spaceObjId, type);
		return type;
	}

	// Decomp port: a name does not find the bases of the story in noBeamBases, some of which come before the
	// base in the game with the same name. Their nicknames do.
	cpp::result<Universe::IBase*, Error> GetBaseByWildcard(const std::wstring& targetBaseName) 
	{
		const auto nameOf = [](const Universe::IBase* base) {
			const auto& hidden = FLHookConfig::c()->general.noBeamBasesHashed;
			const bool isHidden = std::ranges::find(hidden, base->NicknameID) != hidden.end();
			return isHidden ? std::wstring() : ToLower(Hk::Message::GetWStringFromIdS(base->StridName));
		};

		// Search for an exact match at the start of the name
		Universe::IBase* baseinfo = Universe::GetFirstBase();
		while (baseinfo)
		{
			char baseNickname[1024] = "";
			pub::GetBaseNickname(baseNickname, sizeof(baseNickname), baseinfo->NicknameID);

			if (ToLower(stows(baseNickname)) == ToLower(targetBaseName) || nameOf(baseinfo).find(ToLower(targetBaseName)) == 0)
			{
				return baseinfo;
			}
			baseinfo = Universe::GetNextBase();
		}

		// Exact match failed, try a for an partial match
		baseinfo = Universe::GetFirstBase();
		while (baseinfo)
		{
			if (nameOf(baseinfo).find(ToLower(targetBaseName)) != std::wstring::npos)
			{
				return baseinfo;
			}
			baseinfo = Universe::GetNextBase();
		}
		return cpp::fail(Error::InvalidBase);
	}

	cpp::result<ReputationGroupID, Error> GetAffiliation(uint solarId)
	{
		// Decomp port: a base has the affiliation of its object in space. Callers pass either id.
		const auto* base = Universe::GetFirstBase();
		while (base && (uint)base->NicknameID != solarId && (uint)base->SpaceObjectID != solarId)
			base = Universe::GetNextBase();
		const WorldObjectID spaceObjId = base ? base->SpaceObjectID : (WorldObjectID)solarId;

		// The affiliations of a system's objects are there once the system is loaded. FLHook loaded all systems
		// at the start.
		if (base)
			pub::System::LoadSystem(base->SystemID);

		int solarRep = -1;
		if (pub::SpaceObj::GetSolarRep(spaceObjId, solarRep) != 0)
		{
			return cpp::fail(Error::InvalidBase);
		}

		ReputationGroupID baseAff = NO_AFFILIATION;
	    pub::Reputation::GetAffiliation(solarRep, baseAff);
		if (baseAff == NO_AFFILIATION)
		{
			return cpp::fail(Error::InvalidRepGroup);
		}
	    return baseAff;
	}

	cpp::result<float, Error> GetCommodityPrice(BaseId baseId, GoodId goodId)
	{
		float nomPrice = 0.0f;
		pub::Market::GetNominalPrice(goodId, nomPrice);
		if (nomPrice == 0.0f)
		{
			return cpp::fail(Error::InvalidGood);
		}

		float price;
		if (pub::Market::GetPrice(baseId, goodId, price) != 0)
		{
			return cpp::fail(Error::InvalidBase);
		}
		return price;
	}
} // namespace Hk::Solar