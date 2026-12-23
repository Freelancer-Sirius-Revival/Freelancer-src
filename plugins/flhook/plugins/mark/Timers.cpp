#include "Mark.h"
#include "Common/Constants.h"

namespace Plugins::Mark
{
	void TimerSpaceObjMark()
	{
		try
		{
			if (global->config->AutoMarkRadiusInM <= 0.0f) // automarking disabled
				return;

			PlayerData* playerData = nullptr;
			while ((playerData = Players.TraverseActive(playerData)))
			{
				uint client = playerData->ClientID;
				auto ship = Hk::Player::GetShip(client);
				if (ship.has_error() || global->Mark[client].AutoMarkRadius <= 0.0f) // docked or does not want any marking
					continue;

				// Decomp port: GetLocation has no case for IdType::Ship; IdType::Solar takes every object in space.
				const auto clientLocation = Hk::Solar::GetLocation(ship.value(), IdType::Solar);
				if (clientLocation.has_error())
					continue;
				const Vector clientPosition = clientLocation.value().first;

				// Decomp port: a lost object has no position.
				std::erase_if(global->Mark[client].AutoMarkedObjects, [](uint object) { return pub::SpaceObj::ExistsAndAlive(object) != 0; });

				for (uint i = 0; i < global->Mark[client].AutoMarkedObjects.size(); i++)
				{
					auto [targetPosition, _] = Hk::Solar::GetLocation(global->Mark[client].AutoMarkedObjects[i], IdType::Solar).value();
					if (Hk::Math::Distance3D(targetPosition, clientPosition) > global->Mark[client].AutoMarkRadius)
					{
						Hk::Player::MarkObj(client, global->Mark[client].AutoMarkedObjects[i], 0);
						global->Mark[client].DelayedAutoMarkedObjects.push_back(global->Mark[client].AutoMarkedObjects[i]);
						if (i != global->Mark[client].AutoMarkedObjects.size() - 1)
						{
							global->Mark[client].AutoMarkedObjects[i] =
							    global->Mark[client].AutoMarkedObjects[global->Mark[client].AutoMarkedObjects.size() - 1];
							i--;
						}
						global->Mark[client].AutoMarkedObjects.pop_back();
					}
				}

				for (uint i = 0; i < global->Mark[client].DelayedAutoMarkedObjects.size(); i++)
				{
					if (pub::SpaceObj::ExistsAndAlive(global->Mark[client].DelayedAutoMarkedObjects[i]))
					{
						if (i != global->Mark[client].DelayedAutoMarkedObjects.size() - 1)
						{
							global->Mark[client].DelayedAutoMarkedObjects[i] =
							    global->Mark[client].DelayedAutoMarkedObjects[global->Mark[client].DelayedAutoMarkedObjects.size() - 1];
							i--;
						}
						global->Mark[client].DelayedAutoMarkedObjects.pop_back();
						continue;
					}
					auto [targetPosition, _] = Hk::Solar::GetLocation(global->Mark[client].DelayedAutoMarkedObjects[i], IdType::Solar).value();
					if (!(Hk::Math::Distance3D(targetPosition, clientPosition) > global->Mark[client].AutoMarkRadius))
					{
						Hk::Player::MarkObj(client, global->Mark[client].DelayedAutoMarkedObjects[i], 1);
						global->Mark[client].AutoMarkedObjects.push_back(global->Mark[client].DelayedAutoMarkedObjects[i]);
						if (i != global->Mark[client].DelayedAutoMarkedObjects.size() - 1)
						{
							global->Mark[client].DelayedAutoMarkedObjects[i] =
							    global->Mark[client].DelayedAutoMarkedObjects[global->Mark[client].DelayedAutoMarkedObjects.size() - 1];
							i--;
						}
						global->Mark[client].DelayedAutoMarkedObjects.pop_back();
					}
				}
			}
		}
		catch (...)
		{
		}
	}
	void TimerMarkDelay()
	{
		if (!global->DelayedMarks.size())
			return;

		mstime tmTimeNow = Hk::Time::GetUnixMiliseconds();
		for (auto mark = global->DelayedMarks.begin(); mark != global->DelayedMarks.end();)
		{
			if (tmTimeNow - mark->time > 50)
			{
				const auto itemLocation = Hk::Solar::GetLocation(mark->iObj, IdType::Solar);
				const auto itemSystem = Hk::Solar::GetSystemBySpaceId(mark->iObj);
				if (itemLocation.has_error() || itemSystem.has_error())
				{
					mark = global->DelayedMarks.erase(mark);
					continue;
				}
				// for all players
				PlayerData* playerData = nullptr;
				while ((playerData = Players.TraverseActive(playerData)))
				{
					ClientId client = playerData->ClientID;
					if (Players[client].SystemID == itemSystem.value())
					{
						const auto playerLocation = Hk::Solar::GetLocation(client, IdType::Client);
						if (playerLocation.has_value() &&
						    Hk::Math::Distance3D(playerLocation.value().first, itemLocation.value().first) <= g_LootUnseenRadius)
						{
							MarkObject(client, mark->iObj);
						}
					}
				}
				mark = global->DelayedMarks.erase(mark);
			}
			else
			{
				mark++;
			}
		}
	}

} // namespace Plugins::Mark
