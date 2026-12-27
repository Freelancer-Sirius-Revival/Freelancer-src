#include "Global.hpp"

namespace Hk::Math
{
	float Distance3D(Vector v1, Vector v2)
	{
		const float sq1 = v1.x - v2.x;
		const float sq2 = v1.y - v2.y;
		const float sq3 = v1.z - v2.z;
		return sqrt(sq1 * sq1 + sq2 * sq2 + sq3 * sq3);
	}

	cpp::result<float, Error> Distance3DByShip(ShipId ship1, ShipId ship2)
	{
		Vector v1;
		Matrix m1;
		if (pub::SpaceObj::GetLocation(ship1, v1, m1) != 0)
			return cpp::fail(Error::InvalidShip);

		Vector v2;
		Matrix m2;
		if (pub::SpaceObj::GetLocation(ship2, v2, m2) != 0)
			return cpp::fail(Error::InvalidShip);

		return Distance3D(v1, v2);
	}

	Quaternion MatrixToQuaternion(const Matrix& m)
	{
		Quaternion quaternion;
		quaternion.w = sqrt(std::max(0.0f, 1.0f + m.e[0][0] + m.e[1][1] + m.e[2][2])) / 2;
		quaternion.x = sqrt(std::max(0.0f, 1.0f + m.e[0][0] - m.e[1][1] - m.e[2][2])) / 2;
		quaternion.y = sqrt(std::max(0.0f, 1.0f - m.e[0][0] + m.e[1][1] - m.e[2][2])) / 2;
		quaternion.z = sqrt(std::max(0.0f, 1.0f - m.e[0][0] - m.e[1][1] + m.e[2][2])) / 2;
		quaternion.x = (float)_copysign(quaternion.x, m.e[2][1] - m.e[1][2]);
		quaternion.y = (float)_copysign(quaternion.y, m.e[0][2] - m.e[2][0]);
		quaternion.z = (float)_copysign(quaternion.z, m.e[1][0] - m.e[0][1]);
		return quaternion;
	}

	template<typename Str>
	Str VectorToSectorCoord(SystemId systemId, Vector vPos)
	{
		float scale = 1.0;
		if (const Universe::ISystem* iSystem = Universe::GetSystem(systemId))
			scale = iSystem->NavMapScale;

		const float fGridSize = 34000.0f / scale;
		int gridRefX = (int)((vPos.x + (fGridSize * 5)) / fGridSize) - 1;
		int gridRefZ = (int)((vPos.z + (fGridSize * 5)) / fGridSize) - 1;

		gridRefX = std::min(std::max(gridRefX, 0), 7);
		char scXPos = 'A' + char(gridRefX);

		gridRefZ = std::min(std::max(gridRefZ, 0), 7);
		char scZPos = '1' + char(gridRefZ);

		typename Str::value_type szCurrentLocation[100];
		if constexpr (std::is_same_v<Str, std::string>)
			_snprintf_s(szCurrentLocation, std::size(szCurrentLocation), _TRUNCATE, "%c-%c", scXPos, scZPos);
		else
			_snwprintf_s(szCurrentLocation, std::size(szCurrentLocation), _TRUNCATE, L"%C-%C", scXPos, scZPos);

		return szCurrentLocation;
	}

constexpr float PI = std::numbers::pi_v<float>;

	// Convert radians to degrees.
	float Degrees(float rad)
	{
		rad *= 180 / PI;

		// Prevent displaying -0 and prefer 180 to -180.
		if (rad < 0)
		{
			if (rad > -0.005f)
				rad = 0;
			else if (rad <= -179.995f)
				rad = 180;
		}

		// Round to two decimal places here, so %g can display it without decimals.
		if (const float frac = modff(rad * 100, &rad); 
			frac >= 0.5f)
			++rad;
		else if (frac <= -0.5f)
			--rad;

		return rad / 100;
	}

	// Convert an orientation matrix to a pitch/yaw/roll vector.  Based on what
	// Freelancer does for the save game.
	Vector MatrixToEuler(const Matrix& mat)
	{
		const Vector x = {mat.e[0][0], mat.e[1][0], mat.e[2][0]};
		const Vector y = {mat.e[0][1], mat.e[1][1], mat.e[2][1]};
		const Vector z = {mat.e[0][2], mat.e[1][2], mat.e[2][2]};

		Vector vec;
		if (const auto h = static_cast<float>(_hypot(x.x, x.y)); h > 1 / 524288.0f)
		{
			vec.x = Degrees(atan2f(y.z, z.z));
			vec.y = Degrees(atan2f(-x.z, h));
			vec.z = Degrees(atan2f(x.y, x.x));
		}
		else
		{
			vec.x = Degrees(atan2f(-z.y, y.y));
			vec.y = Degrees(atan2f(-x.z, h));
			vec.z = 0;
		}
		return vec;
	}

	uint RgbToBgr(uint color) { return (color & 0xFF000000) | ((color & 0xFF0000) >> 16) | (color & 0x00FF00) | ((color & 0x0000FF) << 16); };

	std::wstring UintToHexString(uint number, uint width, bool addPrefix)
	{
		std::wstringstream stream;
		if (addPrefix)
		{
			stream << L"0x";
		}
		stream << std::setfill(L'0') << std::setw(width) << std::hex << number;
		return stream.str();
	}
}