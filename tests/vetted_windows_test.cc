// The header must compile after <windows.h>, which defines min and max as
// macros. MinGW turns the two off, and other systems do not have them, so there
// this file defines them in the same way.
#if defined(_WIN32)
#include <windows.h>
#endif

#if !defined(min)
// First the standard headers that vetted.hpp includes. Those of Visual Studio
// allow for the macros. The others do not.
#include <array>
#include <charconv>
#include <compare>
#include <concepts>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <version>
#if __has_include(<expected>)
#include <expected>
#endif
#if __has_include(<format>)
#include <format>
#endif
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include <vetted.hpp>

using namespace vetted;

// The rules that read or give a limit.
static_assert(Validated<int, Between<0, 100>>::try_from(5.0) && !Validated<int>::try_from(1e10));
static_assert(!Validated<signed char>::try_from(300) && FitsIn<short>::passes(-32768));
static_assert(AtLeast<1>::min == 1 && AtMost<9>::max == 9);

int main() { return Validated<int, Positive>::parse("5") ? 0 : 1; }
