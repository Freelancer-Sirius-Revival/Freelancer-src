#include "Global.hpp"

namespace Hk::Time
{
	uint GetUnixSeconds()
	{
		return static_cast<uint>(duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
	}
	// Decomp port: 64 bits. FLHook's 32 started again at 0 every 49.7 days, and temporary bans and kicks across that moment went wrong.
	mstime GetUnixMiliseconds()
	{
		return duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	}
} // namespace Hk::Time