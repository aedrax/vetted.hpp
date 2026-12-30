// Built in several ways: as it is, which must compile, and with a double in one place, which
// must not. C++ would change it to an int before the rule. See CMakeLists.txt.
#include <list>
#include <span>
#include <string>

#include <vetted.hpp>

using namespace vetted;

// The `using` line cannot test a list, or a rule that has no definition yet. So these are
// errors at the first use.
struct Small;
#if defined(CUT_ELEMENT)
using Number = Validated<std::list<double>, Each<Small>>;
#elif defined(CUT_NOT)
using Number = Validated<double, Not<Small>>;
#elif defined(CUT_NAMED)
using Number = Validated<double, Named<Small, "small">>;
#elif defined(CUT_ALL_OF)
using Number = Validated<double, AllOf<Positive, Small>>;
#elif defined(CUT_ANY_OF)
using Number = Validated<double, AnyOf<Positive, Small>>;
#else
using Number = Validated<std::list<short>, Each<AllOf<Positive, Named<Small, "small">, Not<Not<Small>>, AnyOf<Even, Small>>>>;
#endif
struct Small {
    static bool passes(int n) { return n < 100; }
    static std::string requirement() { return "< 100"; }
};

// A character can change its sign, a volatile one too. This is here and not in the
// regression test, because -Wsign-conversion warns about it.
struct Ascii {
    static bool passes(unsigned char c) { return c < 128; }
    static std::string requirement() { return "ASCII"; }
};
constexpr bool is_ascii(unsigned char c) { return c < 128; }
using Letters = Validated<std::span<volatile char>, Each<Ascii>, Each<Not<Not<Ascii>>>, Each<Satisfies<is_ascii, "ASCII">>>;

int main() {
    volatile char letters[] = {'a', 'b'};
    return Number::try_from(Number::value_type{99}) && Letters::try_from(std::span<volatile char>(letters)) ? 0 : 1;
}
