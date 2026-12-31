// The header must compile after code that defines macros with common names:
// <windows.h> has min and max, and Unreal Engine has check. MinGW turns the first
// two off, and other systems do not have them, so there this file defines them in
// the same way.
#if defined(_WIN32)
#include <windows.h>
#endif

// First the standard headers that vetted.hpp includes. Those of Visual Studio
// allow for min and max. The others do not.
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

#if !defined(min)
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#define check(condition) do { if (!(condition)) return 2; } while (0)

// Local names in the header. MSVC warns about each global one, if the header lets it. So do
// GCC and Clang with -Wshadow, and GCC 13 also about a global one that comes later.
[[maybe_unused]] constexpr int ch = 1, found = 1, limit = 1, mark = 1, separator = 1, lead = 1, text = 1, v = 1;

#include <vetted.hpp>

[[maybe_unused]] inline std::string prefix = "SKU-", suffix = "1", part = "-", allowed = "SKU-1", reason, type, s;
[[maybe_unused]] constexpr int lo = 1, hi = 1, b = 1, c = 1;

using namespace vetted;

// The rules that read or give a limit.
static_assert(Validated<int, Between<0, 100>>::try_from(5.0) && !Validated<int>::try_from(1e10));
static_assert(!Validated<signed char>::try_from(300) && FitsIn<short>::passes(-32768));
static_assert(AtLeast<1>::min == 1 && AtMost<9>::max == 9);

int main() {
    using Count = Validated<int, Positive>;
    check(Count::parse("5"));
    using Host = Validated<std::string_view, Hostname, NotBlank, NotInText<"a", "b">>;
    check(Host::try_from("a.com") && Host::violation("a"));
    using Sku = Validated<std::string, Utf8, StartsWithVar<prefix>, EndsWithVar<suffix>, ContainsVar<part>, OnlyCharsVar<allowed>>;
    check(Sku::try_from("SKU-11") && Sku::violations("ABC").size() == 4);
#if defined(__cpp_lib_expected)
    check((Count::check)(5) && !(Count::check)(0) && !Count::parse_check("0"));
#endif
    return 0;
}
