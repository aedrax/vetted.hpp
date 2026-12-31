// Built in several ways: as it is, which must compile, and with a double in one place, which
// must not. C++ would change it to an int before the rule. The same for a Satisfies with a
// member that does not fit the type. See CMakeLists.txt.
#include <list>
#include <memory>
#include <optional>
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

// A character can change its sign, a volatile one too.
struct Ascii {
    static bool passes(unsigned char c) { return c < 128; }
    static std::string requirement() { return "ASCII"; }
};
constexpr bool is_ascii(unsigned char c) { return c < 128; }
using Letters = Validated<std::span<volatile char>, Each<Ascii>, Each<Not<Not<Ascii>>>, Each<Satisfies<is_ascii, "ASCII">>>;

// A member that can change the object, an optional, which can be empty, and an array, which
// is always true.
struct Counter {
    int count = 0;
    char name[4] = {};
    bool add() { return ++count > 0; }
    bool some() const { return count > 0; }
    friend bool operator==(const Counter& c, std::nullptr_t) { return c.count == 0; }   // so an optional has it too
};
#if defined(CUT_CONST)
using Counted = Validated<std::shared_ptr<const Counter>, NotNull, Satisfies<&Counter::add, "a count">>;
#elif defined(CUT_CLASS)
using Counted = Validated<std::shared_ptr<int>, NotNull, Satisfies<&Counter::some, "a count">>;
#elif defined(CUT_OPTIONAL)
using Counted = Validated<std::optional<Counter>, Satisfies<&Counter::some, "a count">>;
#elif defined(CUT_ARRAY)
using Counted = Validated<Counter, Satisfies<&Counter::name, "a name">>;
#else
using Counted = Validated<std::shared_ptr<Counter>, NotNull, Satisfies<&Counter::add, "a count">, Satisfies<&Counter::some, "a count">>;
#endif

// A function that returns the problem or nothing. As a bool, it is false if all is well.
std::optional<std::string> problem_of(int n) { return n < 0 ? std::optional<std::string>("negative") : std::nullopt; }
#if defined(CUT_RESULT)
using Checked = Validated<int, Satisfies<problem_of, "a good number">>;
#else
using Checked = Validated<int, Satisfies<[](int n) { return !problem_of(n); }, "a good number">>;
#endif

int main() {
    if (!Checked::try_from(5) || Checked::try_from(-1)) return 1;
    if (Counted::try_from(Counted::value_type{})) return 1;
    volatile char letters[] = {'a', 'b'};
    return Number::try_from(Number::value_type{99}) && Letters::try_from(std::span<volatile char>(letters)) ? 0 : 1;
}
