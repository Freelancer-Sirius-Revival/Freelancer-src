#pragma once

#ifdef SERVER
	#include <ext/Sql.hpp>
#if FLHOOK_PORT_FULL
	#pragma warning(push, 0)
	#include <ext/jpcre2.hpp>
	#pragma warning(pop)
using jp = jpcre2::select<char>;
using jpWide = jpcre2::select<wchar_t>;
#endif
	#include <ext/result.hpp>
	#include <ext/Wildcard.hpp>
	#include "magic_enum.hpp"
	// Decomp port: newer magic_enum keeps its stream operators in a header of their own.
	#include "magic_enum_iostream.hpp"

#if FLHOOK_PORT_FULL
	#pragma comment(lib, "pcre2-8.lib")
	#pragma comment(lib, "pcre2-16.lib")
	#pragma comment(lib, "pcre2-32.lib")
	#pragma comment(lib, "pcre2-posix.lib")
#endif
#else
	#ifdef FMT
		#include "fmt/core.h"
		#include "fmt/format.h"
		#include "fmt/xchar.h"
	#endif

	#ifdef SQL
		#include <ext/Sql.hpp>
	#endif

	#ifdef PCRE2
		#pragma warning(push, 0)
		#include <ext/jpcre2.hpp>
		#pragma warning(pop)
using jp = jpcre2::select<char>;
using jpWide = jpcre2::select<wchar_t>;
		#pragma comment(lib, "pcre2-8.lib")
		#pragma comment(lib, "pcre2-16.lib")
		#pragma comment(lib, "pcre2-32.lib")
		#pragma comment(lib, "pcre2-posix.lib")
	#endif

	#ifdef RESULT
		#include <ext/result.hpp>
	#endif

	#ifdef WILDCARD
		#include <ext/Wildcard.hpp>
	#endif

	#ifdef ENUM
		#include "magic_enum.hpp"
	#endif

	#ifdef JSON
		#include <nlohmann/json.hpp>
	#endif

	#ifdef REFL
		#include "refl.hpp"
	#endif

#endif