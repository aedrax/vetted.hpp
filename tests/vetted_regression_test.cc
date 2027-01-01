// Regression tests: each section is a bug that let a bad value in, or that
// broke a promise in the docs. Same style as vetted_test.cc.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <forward_list>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <ratio>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <vetted.hpp>

namespace {

int failures = 0;

#define CHECK(...)                                                              \
    do {                                                                        \
        if (!(__VA_ARGS__)) {                                                   \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__);  \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

using namespace vetted;

using Quantity = Validated<int16_t, Positive, AtMost<1000>>;
using Percent  = Validated<int, Between<0, 100>>;

// The message that the throwing constructor in `make` gives, or nullopt.
std::optional<std::string> thrown(auto make) {
    try {
        static_cast<void>(make());
        return std::nullopt;
    } catch (const std::invalid_argument& e) {
        return e.what();
    }
}

// True if each function of V takes a U.
template <typename V, typename U>
constexpr bool takes = std::is_constructible_v<V, U> && requires(U u) {
    V::try_from(u);
    V::violation(u);
    V::violations(u);
    V::for_each_violation(u, [](auto) {});
};
template <typename V, typename U>
constexpr bool refuses = !std::is_constructible_v<V, U> && !requires(U u) { V::try_from(u); } &&
                         !requires(U u) { V::violation(u); } && !requires(U u) { V::violations(u); } &&
                         !requires(U u) { V::for_each_violation(u, [](auto) {}); } && !requires(U u) { V::check(u); };

// ---------------------------------------------------------------------------
// 1. A number that T cannot represent fails. It is not cut down to fit.
// ---------------------------------------------------------------------------

// True if V{Raw} is a constant expression, so `constexpr V v{Raw};` builds.
template <typename V, auto Raw>
concept Builds = requires { typename std::bool_constant<(static_cast<void>(V{Raw}), true)>; };

static_assert(Builds<Quantity, 1000>);
static_assert(!Builds<Quantity, 1001>);
static_assert(!Builds<Quantity, 65537>);

static_assert(Quantity::try_from(5) && Quantity::try_from(5L) && Quantity::try_from(5u));
static_assert(!Quantity::try_from(65537) && !Quantity::try_from(-65535));
static_assert(!Percent::try_from(4294967301LL));   // 5 in the low 32 bits
static_assert(!Validated<uint16_t, PortNumber>::try_from(65616));  // 80 in the low 16 bits

// A sign change is a change of value.
static_assert(!Validated<unsigned, NonZero>::try_from(-1));
static_assert(!Validated<int, NonZero>::try_from(4294967295u));

// Floating point: whole numbers in range only.
static_assert(Percent::try_from(3.0) && !Percent::try_from(3.99) && !Percent::try_from(-0.5));
static_assert(!Percent::try_from(1e300) && !Percent::try_from(std::numeric_limits<double>::infinity()));

// The limits of a type are in, and the next value out is not.
template <typename T>
using Any = Validated<T>;
static_assert(Any<int8_t>::try_from(127) && !Any<int8_t>::try_from(128));
static_assert(Any<int8_t>::try_from(-128.0) && !Any<int8_t>::try_from(-129.0));
static_assert(Any<int32_t>::try_from(2147483647.0) && !Any<int32_t>::try_from(2147483648.0));
static_assert(Any<int64_t>::try_from(-9223372036854775808.0) && !Any<int64_t>::try_from(9223372036854775808.0));
static_assert(!Any<uint64_t>::try_from(18446744073709551616.0f) && !Any<uint64_t>::try_from(-1));
static_assert(Any<bool>::try_from(1) && !Any<bool>::try_from(2));
static_assert(Any<char>::try_from(97) && !Any<char>::try_from(300));

// A floating-point T rounds, as any double does. The rules see the result.
static_assert(Validated<double, Positive>::try_from(5) && Validated<float, Positive>::try_from(0.5));

// Other types that read as a number.
enum Unscoped { kSmall = 7, kBig = 65537 };
static_assert(Quantity::try_from(kSmall) && !Quantity::try_from(kBig));
static_assert(!Quantity::try_from(Validated<int, Positive>{65537}));
static_assert(Quantity{Validated<int, Positive>{7}} == 7);

#pragma pack(push, 1)
struct Wire { char tag; int32_t quantity; };
#pragma pack(pop)
static_assert(sizeof(Wire) == 5);

void test_not_representable() {
    int raw = 65537;
    const char* const message = "value 65537: expected representable in a signed 16-bit integer";
    CHECK(!Quantity::try_from(raw));
    CHECK(Quantity::violation(raw) == message);
    CHECK(thrown([&] { return Quantity(raw); }) == message);
    CHECK(thrown([&] { return Quantity{raw}; }) == message);
    CHECK(thrown([&] { return Quantity(Validated<int, Positive>{raw}); }) == message);

    // The message has the value that came in, and a value in range gets the
    // message of the rule that it fails.
    CHECK(Quantity::violation(70000) == "value 70000: expected representable in a signed 16-bit integer");
    CHECK(Quantity::violation(5000) == "value 5000: expected <= 1000");
    CHECK(Any<uint8_t>::violation(-1) == "value -1: expected representable in an unsigned 8-bit integer");
    CHECK(Any<bool>::violation(2) == "value 2: expected 0 or 1");
    CHECK(!Quantity::violation(250));

    // At runtime, because GCC 11 cannot compare a NaN at compile time.
    CHECK(!Percent::try_from(std::numeric_limits<double>::quiet_NaN()));

    std::atomic<int> shared{65537};
    CHECK(!Quantity::try_from(shared));
    shared = 250;
    CHECK(Quantity(shared) == 250);

    // A misaligned field of a packed struct, as in a wire format. It is read by
    // value. UndefinedBehaviorSanitizer reports a reference to it.
    alignas(int32_t) Wire wire{'q', 65537};
    CHECK(!Quantity::try_from(wire.quantity));
    wire.quantity = 250;
    CHECK(Quantity::try_from(wire.quantity) == Quantity{250});
    CHECK(Quantity{wire.quantity} == 250 && !Quantity::violation(wire.quantity));
    CHECK(!Validated<int32_t, Positive>::violation(wire.quantity));
    CHECK(Validated<int32_t, Positive>::violations(wire.quantity).empty());

#if defined(__cpp_lib_expected)
    CHECK(Quantity::check(raw).error() == message);
    CHECK(Quantity::check(250).value() == 250);
#endif
}

// ---------------------------------------------------------------------------
// 1, for an enum class: an integer is not cut down to fit either.
// ---------------------------------------------------------------------------

enum class Carrier : uint8_t { post = 1, courier = 2 };
enum class Offset : int16_t {};
enum Weekday : unsigned char { monday, tuesday };
enum NoFixedType { zero_, one_ };
using KnownCarrier = Validated<Carrier, In<Carrier::post, Carrier::courier>>;
static_assert(KnownCarrier::try_from(1) == Carrier::post && KnownCarrier::try_from(uint64_t{2}) == Carrier::courier);
static_assert(!KnownCarrier::try_from(257) && !KnownCarrier::try_from(-255) && !KnownCarrier::try_from(3) && KnownCarrier{1} == Carrier::post);
static_assert(Any<Offset>::try_from(-1) == Offset{-1} && !Any<Offset>::try_from(65535) && Any<Weekday>::try_from(1) == tuesday && !Any<Weekday>::try_from(256));
// Only an integer, and only if a cast of each value is defined.
template <typename V, typename U>
constexpr bool takes_raw = std::is_constructible_v<V, U> && requires(const U& u) { V::try_from(u); V::violation(u); V::violations(u); };
static_assert(takes_raw<KnownCarrier, Carrier> && takes_raw<KnownCarrier, char> && !takes_raw<KnownCarrier, bool> && !takes_raw<KnownCarrier, double>);
static_assert(!takes_raw<KnownCarrier, Weekday> && !takes_raw<KnownCarrier, const char*> && !takes_raw<Any<NoFixedType>, int>);
static_assert(!std::is_convertible_v<int, KnownCarrier>);   // explicit, as for each raw value
enum class OnOff : bool { off, on };
enum class Letter : char { a = 'a' };
template <typename V>
concept Reads = requires { V::parse("1"); V::parse_violation("1"); };
static_assert(Reads<KnownCarrier> && Reads<Any<Offset>> && !Reads<Any<OnOff>> && !Reads<Any<Letter>> && !Reads<Any<NoFixedType>>);

void test_enum() {
    CHECK(KnownCarrier::violation(257) == "value 257: expected representable in an unsigned 8-bit integer");
    CHECK(KnownCarrier::violation(7) == "value 7: expected one of {1 2}" && KnownCarrier::violation(2) == std::nullopt);
    CHECK(KnownCarrier::violations(-1).size() == 1 && KnownCarrier::violations(7).size() == 1);
    int visits = 0;
    KnownCarrier::for_each_violation(257, [&]<typename Rule>(Rule) { visits += std::is_same_v<Rule, FitsIn<uint8_t>>; });
    KnownCarrier::for_each_violation(7, [&]<typename Rule>(Rule) { visits += std::is_same_v<Rule, In<Carrier::post, Carrier::courier>>; });
    CHECK(visits == 2);
    CHECK(thrown([] { return KnownCarrier{257}; }) == "value 257: expected representable in an unsigned 8-bit integer");
    // parse reads the number of an enum, not its name.
    CHECK(KnownCarrier::parse("2") == Carrier::courier && !KnownCarrier::parse("3") && !KnownCarrier::parse("257") && !KnownCarrier::parse("post"));
    CHECK(Any<Offset>::parse("-1") == Offset{-1} && Any<Weekday>::parse("1") == tuesday && !KnownCarrier::parse(static_cast<const char*>(nullptr)));
    CHECK(KnownCarrier::parse_violation("post") == "value \"post\": expected a whole number >= 0" && KnownCarrier::parse_violation("1") == std::nullopt);
    CHECK(KnownCarrier::parse_violation("257") == "value \"257\": expected representable in an unsigned 8-bit integer");
    CHECK(KnownCarrier::parse_violation("7") == "value 7: expected one of {1 2}");
#if defined(__cpp_lib_expected)
    CHECK(KnownCarrier::check(2) == Carrier::courier && KnownCarrier::check(7).error() == "value 7: expected one of {1 2}");
    CHECK(KnownCarrier::parse_check("2") == Carrier::courier && KnownCarrier::parse_check("7").error() == "value 7: expected one of {1 2}");
#endif
}

// ---------------------------------------------------------------------------
// 2. A value and a rule parameter of different types compare by value.
// ---------------------------------------------------------------------------

struct Header { char bytes[8]; };

// A negative value against an unsigned parameter.
static_assert(!Validated<int, AtLeast<sizeof(Header)>>::try_from(-1));
static_assert(Validated<int, AtLeast<sizeof(Header)>>::try_from(8));
static_assert(!Validated<int, GreaterThan<0u>>::try_from(-1) && Validated<int, GreaterThan<0u>>::try_from(1));
static_assert(Validated<int, AtMost<sizeof(Header)>>::try_from(-1) && Validated<int, LessThan<8u>>::try_from(-1));
static_assert(!Validated<int, In<4294967295u>>::try_from(-1) && Validated<int, NotIn<4294967295u>>::try_from(-1));
static_assert(!Validated<int, Between<0u, 100u>>::try_from(-1));

// An unsigned value against a negative parameter.
static_assert(Validated<unsigned, AtLeast<-1>>::try_from(5u) && !Validated<unsigned, AtMost<-1>>::try_from(5u));

// Multiples, with the sign on either side.
static_assert(Validated<int, MultipleOf<5u>>::try_from(-5) && !Validated<int, MultipleOf<5u>>::try_from(-1));
static_assert(Validated<unsigned, MultipleOf<-5>>::try_from(10u) && !Validated<unsigned, MultipleOf<-5>>::try_from(11u));
static_assert(Validated<int, Aligned<std::size_t{512}>>::try_from(std::numeric_limits<int>::min()));

// A mask that is narrower than the value.
static_assert(!Validated<uint64_t, OnlyBits<0xFFu>>::try_from(uint64_t{1} << 40));
static_assert(!Validated<uint64_t, OnlyBits<0xFFFFFFFF>>::try_from(uint64_t{1} << 40));
static_assert(Validated<uint64_t, OnlyBits<0xFFu>>::try_from(uint64_t{0xFF}));
static_assert(!Validated<int64_t, OnlyBits<0xFFFFFFFFu>>::try_from(int64_t{-1}));

// The elements of a container can be a char or a Validated type.
static_assert(!Each<AtLeast<0u>>::passes(std::array{Validated<int>{-1}}));
static_assert(Validated<char, In<'a', 'b'>>::try_from('b') && Validated<bool, In<true>>::try_from(true));

// Floating point uses the operators as they are, so a NaN fails each one.
static_assert(Validated<double, AtLeast<0>, AtMost<1.5>>::try_from(1.5));

// The Var forms. A signed variable for a size is a common one.
int         minus_one   = -1;
std::size_t header_size = sizeof(Header);
unsigned    pack        = 5;
unsigned    low_byte    = 0xFF;
int         max_items   = -1;
std::vector<unsigned> allowed{4294967295u};

void test_mixed_types() {
    CHECK(!Validated<int, AtLeastVar<header_size>>::try_from(-1));
    CHECK(!Validated<int, GreaterThanVar<header_size>>::try_from(-1));
    CHECK(Validated<int, AtMostVar<header_size>>::try_from(-1).has_value());
    CHECK(Validated<int, LessThanVar<header_size>>::try_from(-1).has_value());
    CHECK(Validated<int, MultipleOfVar<pack>>::try_from(-5).has_value());
    CHECK(!Validated<int, MultipleOfVar<pack>>::try_from(-1));
    // This division stopped the program with a signal.
    CHECK(Validated<int, MultipleOfVar<minus_one>>::try_from(std::numeric_limits<int>::min()).has_value());
    CHECK(Validated<int64_t, MultipleOf<-1>>::try_from(std::numeric_limits<int64_t>::min()).has_value());
    CHECK(!Validated<uint64_t, OnlyBitsVar<low_byte>>::try_from(uint64_t{1} << 40));
    CHECK(!Validated<int, InVar<allowed>>::try_from(-1));
    CHECK(!Validated<std::string, SizeAtMostVar<max_items>>::try_from("abc"));
    CHECK(Validated<std::string, SizeAtLeastVar<max_items>>::try_from("abc").has_value());

    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!AtLeast<0>::passes(nan) && !AtMost<0>::passes(nan));
    CHECK(!LessThan<0>::passes(nan) && !GreaterThan<0>::passes(nan));
}

// ---------------------------------------------------------------------------
// 3. Reading a value out does not copy it.
// ---------------------------------------------------------------------------

using Name = Validated<std::string, NonEmpty>;

std::string_view first_word(const std::string& s) { return std::string_view(s).substr(0, s.find(' ')); }
const std::string* address_of(const std::string& s) { return &s; }

static_assert(std::is_convertible_v<const Name&, std::string> && std::is_convertible_v<Name, const std::string&>);
static_assert(!std::is_convertible_v<Name&, std::string&>);   // still read-only

void test_read_out() {
    const Name name{std::string(60, 'x') + " y"};
    // The function gets the string in `name`. A copy would die at the end of
    // the statement, and the view with it.
    CHECK(address_of(name) == &name.get());
    const std::string_view word = first_word(name);
    CHECK(word.data() == name.get().data());
    CHECK(word == std::string(60, 'x'));

    // A reference to a value that stays alive is safe. No warning here either.
    const std::string& reference = name;
    CHECK(&reference == &name.get());

    // A number, a pointer or a view that comes out of a temporary is safe, so
    // the compiler must not warn about it.
    const int number = Validated<int, Positive>{5};
    const int* const pointer = Validated<const int*, NotNull>{&number};
    const std::string_view view = Validated<std::string_view, NonEmpty>{"abc"};
    CHECK(*pointer == 5 && view == "abc");

    // A copy is still one conversion away.
    std::string copy = name;
    copy[0] = '!';
    CHECK(name.get()[0] == 'x');
}

// ---------------------------------------------------------------------------
// 4. A value that is moved in is not copied.
// ---------------------------------------------------------------------------

// Counts its copies.
struct Counted {
    static inline int copies = 0;
    Counted() = default;
    Counted(const Counted&) { ++copies; }
    Counted(Counted&&) noexcept {}
    Counted& operator=(const Counted&) = delete;
};

struct AnyCounted {
    static constexpr bool passes(const Counted&) { return true; }
    static std::string requirement() { return "anything"; }
};
struct MoreCounted : AnyCounted {};

using Wide   = Validated<Counted, AnyCounted>;
using Narrow = Wide::With<MoreCounted>;

int copies_in(auto make) {
    Counted::copies = 0;
    static_cast<void>(make());
    return Counted::copies;
}

using OwnedInt = Validated<std::unique_ptr<int>, NotNull>;
static_assert(!std::is_copy_constructible_v<OwnedInt> && std::is_nothrow_move_constructible_v<OwnedInt>);

void test_moves() {
    CHECK(copies_in([] { return Wide{Counted{}}; }) == 0);
    CHECK(copies_in([] { return Wide::try_from(Counted{}); }) == 0);
    // Widening and narrowing.
    CHECK(copies_in([] { return Wide(Narrow{Counted{}}); }) == 0);
    CHECK(copies_in([] { return Narrow(Wide{Counted{}}); }) == 0);
    CHECK(copies_in([] { return Narrow::try_from(Wide{Counted{}}); }) == 0);

    // An lvalue is copied one time, and does not change.
    const Counted raw;
    const Narrow narrow{Counted{}};
    CHECK(copies_in([&] { return Wide{raw}; }) == 1);
    CHECK(copies_in([&] { return Wide::try_from(raw); }) == 1);
    CHECK(copies_in([&] { return Wide(narrow); }) == 1);

#if defined(__cpp_lib_expected)
    CHECK(copies_in([] { return Wide::check(Counted{}); }) == 0);
    CHECK(copies_in([] { return Narrow::check(Wide{Counted{}}); }) == 0);
#endif

    // A type that cannot be copied.
    const OwnedInt owned{std::make_unique<int>(5)};
    CHECK(*owned.get() == 5);
    CHECK(OwnedInt::try_from(std::make_unique<int>(5)).has_value());
    CHECK(!OwnedInt::try_from(nullptr));
    CHECK(OwnedInt::violation(nullptr) == "value: expected not null");
    CHECK(thrown([] { return OwnedInt{nullptr}; }) == "value: expected not null");
}

// ---------------------------------------------------------------------------
// 5. A rule about an enum class or text can say what it expected.
// ---------------------------------------------------------------------------

// These rules compiled with try_from, but not with the constructor, violation
// or check, because the message used std::to_string for each allowed value.
enum class Color : unsigned char { kRed, kGreen, kBlue };
using Primary = Validated<Color, In<Color::kRed, Color::kBlue>>;
static_assert(Primary{Color::kBlue}.get() == Color::kBlue);

std::vector<Color> sold_out{Color::kRed};
Color darkest = Color::kGreen;

const std::vector<std::string> levels{"debug", "info"};
constexpr std::array<std::string_view, 2> level_views{"debug", "info"};
constexpr std::array<const char*, 3> level_pointers{"debug", "info", nullptr};
const std::vector<std::string> no_levels;

void test_messages() {
    CHECK(Primary::violation(Color::kGreen) == "value 1: expected one of {0 2}");
    CHECK(thrown([] { return Primary{Color::kGreen}; }) == "value 1: expected one of {0 2}");
    CHECK(Validated<Color, NotIn<Color::kRed>>::violation(Color::kRed) == "value 0: expected not one of {0}");
    CHECK(Validated<Color, NotInVar<sold_out>>::violation(Color::kRed) == "value 0: expected not one of {0}");
    CHECK(Validated<Color, AtMost<Color::kGreen>>::violation(Color::kBlue) == "value 2: expected <= 1");
    CHECK(Validated<Color, AtMostVar<darkest>>::violation(Color::kBlue) == "value 2: expected <= 1");

    const char* const message = "value \"loud\": expected one of {\"debug\" \"info\"}";
    CHECK(Validated<std::string, InVar<levels>>::violation("loud") == message);
    CHECK(Validated<std::string_view, InVar<level_views>>::violation("loud") == message);
    CHECK(thrown([] { return Validated<std::string, InVar<levels>>{"loud"}; }) == message);
    CHECK(Validated<std::string, InVar<levels>>{"info"}.get() == "info");
    CHECK(InVar<level_pointers>::requirement() == "one of {\"debug\" \"info\" null}");
    CHECK(InVar<no_levels>::requirement() == "one of {}");
    CHECK(NotIn<nullptr>::requirement() == "not one of {null}");

    // The value itself prints as before.
    CHECK(vetted::describe_value(std::string{"abc"}) == "value \"abc\"");
    CHECK(vetted::describe_value(level_pointers[0]) == "value");
    CHECK(vetted::describe_value(Header{}) == "value");
}

// ---------------------------------------------------------------------------
// 6. A message is safe to log.
// ---------------------------------------------------------------------------

using AnyText = Validated<std::string, Satisfies<[](const auto&) { return false; }, "nothing">>;

std::string shown(const std::string& text) {
    const std::string message = AnyText::violation(text).value();
    return message.substr(0, message.rfind(": expected"));
}

using Password = Validated<std::string, Secret, SizeAtLeast<8>>;
inline const std::vector<Password> known_passwords{Password{"hunter2hunter2"}, Password{"hunter22"}};
inline const Password first_password{"hunter2hunter2"};
struct SecretName : Validated<std::string, NonEmpty, Secret> { using Validated::Validated; };
struct SecretCode : Validated<int, Secret> { using Validated::Validated; };
struct PlainName : Validated<std::string, NonEmpty> { using Validated::Validated; };
// Such a struct can have a conversion or a get() of its own.
struct Cents : Validated<int, NonNegative> {
    using Validated::Validated;
    constexpr operator double() const { return get() / 100.0; }
};
struct SecretCents : Validated<int, Secret> {
    using Validated::Validated;
    constexpr operator double() const { return get() / 100.0; }
};
struct Decimal : Validated<std::string, OnlyChars<"0123456789.">> {
    using Validated::Validated;
    operator double() const { return std::stod(get()); }
};
struct Digit : Validated<int, Positive> {
    using Validated::Validated;
    using Validated::get;
    constexpr int get(int base) const { return get() % base; }
};
template <typename... Rules>
struct Numbered : Validated<std::string, Rules...> {   // "#12"
    using Validated<std::string, Rules...>::Validated;
    operator std::string_view() const { return std::string_view(this->get()).substr(1); }
};
struct ExplicitCents : Validated<int, Secret> {
    using Validated::Validated;
    constexpr explicit operator double() const { return get() / 100.0; }   // not for a conversion to a Validated
};
struct Token : Validated<std::string, Secret> {
    using Validated::Validated;
    std::string get(std::size_t size) const { return Validated::get().substr(0, size); }   // hides the other get()
};
struct PinWithText : Validated<int, Secret> {
    std::string text;
    explicit PinWithText(int n) : Validated(n), text("#" + std::to_string(n)) {}
    operator std::string_view() const { return text; }
};
struct SecretPointer : Validated<const char*, Secret> { using Validated::Validated; };
struct PinWithPointer : Validated<int, Secret> {
    using Validated::Validated;
    operator const char*() const { return get() == 7 ? "7" : "hunter2"; }
};
using AdminPassword = Validated<SecretName, StartsWith<"adm">>;   // the secret is in its T
struct AdminName : AdminPassword { using AdminPassword::AdminPassword; };
using Pin      = Validated<int, Secret, Between<0, 999999>>;

void test_safe_messages() {
    // Text from outside cannot start a new line or send an escape code.
    CHECK(shown("a\nERROR forged\r\t") == "value \"a\\nERROR forged\\r\\t\"");
    CHECK(shown("\x1b[31m\x7f") == "value \"\\x1B[31m\\x7F\"");
    CHECK(shown("say \"hi\" \\") == "value \"say \\\"hi\\\" \\\\\"");
    CHECK(shown(std::string("a\0b", 3)) == "value \"a\\x00b\"");
    // UTF-8 stays as it is, except for its control characters (U+009B here).
    CHECK(shown("caf\xC3\xA9") == "value \"caf\xC3\xA9\"");
    CHECK(shown("\xC2\x9B" "31m \xC2\xA9") == "value \"\\xC2\\x9B31m \xC2\xA9\"");
    CHECK(shown("caf\xE9") == "value \"caf\\xE9\"");
    // So do the line separators (U+2028) and what changes the text direction
    // (U+202E). The characters next to them stay (U+2027, U+202F).
    CHECK(shown("a\xE2\x80\xA8" "b") == "value \"a\\xE2\\x80\\xA8b\"");
    CHECK(shown("\xE2\x80\xAE" "gpj.exe") == "value \"\\xE2\\x80\\xAEgpj.exe\"");
    CHECK(shown("\xD8\x9C\xE2\x81\xA9") == "value \"\\xD8\\x9C\\xE2\\x81\\xA9\"");
    CHECK(shown("\xE2\x80\xA7\xE2\x80\xAF") == "value \"\xE2\x80\xA7\xE2\x80\xAF\"");

    // Long text is cut, and not in the middle of a character.
    const std::string hundred(100, 'x');
    CHECK(shown(hundred) == "value \"" + hundred + "\"");
    CHECK(shown(hundred + "y") == "value \"" + hundred + "\"... (101 bytes)");
    const std::string euro = "\xE2\x82\xAC";
    CHECK(shown(hundred.substr(1) + euro) == "value \"" + hundred.substr(1) + "\"... (102 bytes)");
    CHECK(shown(hundred.substr(2) + euro) == "value \"" + hundred.substr(2) + "\"... (101 bytes)");
    CHECK(shown(hundred.substr(3) + euro + "y") == "value \"" + hundred.substr(3) + euro + "\"... (101 bytes)");
    CHECK(shown(std::string(200, '\x80')).ends_with("\"... (200 bytes)"));

    // A secret text that a number type reads.
    using Digits = Validated<int, Between<0, 9999>>;
    using PinText = Validated<std::string, Secret, NonEmpty>;
    CHECK(Digits::parse_violation(PinText{"12a4"}) == "value: expected a whole number");
    CHECK(Digits::parse_violation(PinText{"12345"}) == "value: expected >= 0 and <= 9999" && !Digits::parse_violation(PinText{"12"}));
    CHECK(Digits::parse_violation(Validated<const char*, Secret>{"12a4"}) == "value: expected a whole number");
    CHECK(Digits::parse_violation(Validated<const char*, Secret>{static_cast<const char*>(nullptr)}) == "value: expected not null");
    CHECK(Digits::parse_violation(Validated<std::string, NonEmpty>{"12a4"}) == "value \"12a4\": expected a whole number");
#if defined(__cpp_lib_expected)
    CHECK(Digits::parse_check(PinText{"12a4"}).error() == "value: expected a whole number" && Digits::parse_check(PinText{"12"}) == Digits{12});
#endif
    // A secret does not get into a message, whichever way it comes in.
    const std::string message = "value: expected of size >= 8";
    CHECK(Password::violation("hunter2") == message);
    CHECK(thrown([] { return Password{"hunter2"}; }) == message);
    CHECK(Password::With<SizeAtLeast<12>>::violation(Password{"hunter2hunter2"}) == std::nullopt);
    CHECK(Password::With<SizeAtLeast<12>>::violation(Password{"hunter22"}) == "value: expected of size >= 12");
    // To a type with no Secret.
    using Long = Validated<std::string, SizeAtLeast<12>>;
    CHECK(Long::violation(Password{"hunter22"}) == "value: expected of size >= 12");
    CHECK(thrown([] { return Long{Password{"hunter22"}}; }) == "value: expected of size >= 12");
    using Small = Validated<int16_t, AtMost<10>>;
    CHECK(Small::violation(Pin{123456}) == "value: expected representable in a signed 16-bit integer");
    CHECK(Small::violation(Pin{1234}) == "value: expected <= 10");
    CHECK(thrown([] { return Small{Pin{1234}}; }) == "value: expected <= 10");
    CHECK(Pin::violation(int64_t{1} << 40) == "value: expected representable in a signed 32-bit integer");
    // Inside a combinator.
    CHECK(Either<Password, Long>::violation("hunter2")->starts_with("value: "));
    // Also not in the text of a rule.
    CHECK(InVar<known_passwords>::requirement() == "one of {(secret) (secret)}");
    CHECK(AtLeastVar<first_password>::requirement() == ">= (secret)");
    CHECK(StartsWithVar<first_password>::requirement() == "starting with (secret)" && EndsWithVar<first_password>::requirement() == "ending with (secret)");
    CHECK(ContainsVar<first_password>::requirement() == "containing (secret)" && OnlyCharsVar<first_password>::requirement() == "only characters from (secret)");
    CHECK(StartsWithVar<first_password>::passes("hunter2hunter2!") && !StartsWithVar<first_password>::passes("x"));
    // And not from a struct that inherits from a type with Secret.
    using ShortView = Validated<std::string_view, SizeAtMost<3>>;
    CHECK(ShortView::violation(SecretName{"hunter2"}) == "value: expected of size <= 3");
    CHECK(thrown([] { return ShortView{SecretName{"hunter2"}}; }) == "value: expected of size <= 3");
    CHECK((Validated<std::vector<SecretName>, Each<StartsWith<"x">>>::violation({SecretName{"hunter2"}}) == "element 0: value: expected starting with \"x\""));
    CHECK(Small::violation(SecretCode{1234}) == "value: expected <= 10" && Small::parse_violation(SecretName{"1234"}) == "value: expected <= 10");
    CHECK(Small::violation(SecretCode{5}) == std::nullopt && ShortView::try_from(SecretName{"abc"}) == std::string_view("abc"));
    CHECK(vetted::describe_value(SecretName{"hunter2"}) == "value" && detail::to_text(SecretCode{1234}) == "(secret)");
    using Euros = Validated<double, AtMost<20>>;
    CHECK(Euros{Cents{1234}} == 12.34 && Euros::try_from(Cents{1234}) == 12.34 && Euros::violation(Cents{2500}) == Euros::violation(25.0));
    CHECK(Euros{SecretCents{1234}} == 12.34 && Euros::violation(SecretCents{2500}) == "value: expected <= 20");
    CHECK(Euros::try_from(Decimal{"12.5"}) == 12.5 && !Euros::try_from(Decimal{"25"}));
    CHECK(vetted::describe_value(Digit{7}) == "value 7" && Euros(Digit{7}) == 7.0 && Digit{17}.get(10) == 7);
    CHECK(Small::parse(Numbered<>{"#7"}) == 7 && Small::parse_violation(Numbered<>{"#7"}) == std::nullopt);
    CHECK(Small::parse(Numbered<Secret>{"#7"}) == 7 && Small::parse_violation(Numbered<Secret>{"#7"}) == std::nullopt);
    CHECK(Small::parse_violation(Numbered<Secret>{"#77"}) == "value: expected <= 10");
    CHECK(Euros::violation(ExplicitCents{1234}) == "value: expected <= 20" && Euros{ExplicitCents{12}} == 12.0);
    CHECK(Small::parse_violation(Token{"hunter2"}) == "value: expected a whole number" && Small::parse(Token{"7"}) == 7);
    CHECK(Small::parse_violation(PinWithText{31337}) == "value: expected a whole number");
    CHECK(Small::parse_violation(PinWithPointer{8}) == "value: expected a whole number" && Small::parse_violation(PinWithPointer{7}) == std::nullopt);
    CHECK(Small::parse_violation(SecretPointer{"hunter2"}) == "value: expected a whole number" && Small::parse_violation(SecretPointer{"7"}) == std::nullopt);
    CHECK(PlainName{"green "} + PlainName{"tea"} == "green tea");
    const AdminPassword admin{SecretName{"admin-hunter2"}};
    CHECK(ShortView::violation(admin) == "value: expected of size <= 3" && Small::parse_violation(admin) == "value: expected a whole number");
    CHECK(ShortView::violation(AdminName{SecretName{"admin-hunter2"}}) == "value: expected of size <= 3");
    CHECK(vetted::describe_value(PlainName{"tea"}) == "value \"tea\"" && ShortView::violation(PlainName{"green tea"}) == "value \"green tea\": expected of size <= 3");
    CHECK(Validated<int, Named<AllOf<Secret, Positive>, "a key">>::violation(-7) == "value: expected a key");
    CHECK(vetted::describe_value(Pin{1234}) == "value");
#if defined(__cpp_lib_expected)
    CHECK(Password::check("hunter2").error() == message);
    CHECK(Small::check(Pin{1234}).error() == "value: expected <= 10");
    CHECK(Long::check(Password{"hunter22"}).error() == "value: expected of size >= 12");
#endif
}

void test_character() {
    using Answer = Validated<char, In<'y', 'n'>>;
    CHECK(Answer::violation('x') == "value 'x': expected one of {'y' 'n'}");
    // From outside, so it is escaped as text is. The other quote is not.
    CHECK(Answer::violation('\n') == "value '\\n': expected one of {'y' 'n'}");
    CHECK(Answer::violation('\'') == "value '\\'': expected one of {'y' 'n'}");
    CHECK(vetted::describe_value('"') == "value '\"'" && vetted::describe_value(std::string("'")) == "value \"'\"");
    CHECK(vetted::describe_value('\0') == "value '\\x00'" && vetted::describe_value('\xE9') == "value '\\xE9'");
    CHECK(Validated<std::string, Each<In<'a', 'b'>>>::violation("abc") == "element 2: value 'c': expected one of {'a' 'b'}");
    CHECK(Validated<char, Secret, AtLeast<'a'>>::violation('A') == "value: expected >= 'a'");
    // These two are numbers.
    CHECK(Validated<int8_t, Positive>::violation(int8_t{-65}) == "value -65: expected > 0");
    CHECK(Validated<uint8_t, In<uint8_t{65}>>::violation(uint8_t{66}) == "value 66: expected one of {65}");
}

// ---------------------------------------------------------------------------
// 7. A rule about a duration can say what it expected.
// ---------------------------------------------------------------------------

using namespace std::chrono_literals;
constexpr auto max_wait = 5s;
constexpr auto one_tick = std::chrono::duration<int, std::ratio<1, 60>>{1};
using Timeout = Validated<std::chrono::milliseconds, AtMostVar<max_wait>>;

void test_durations() {
    CHECK(Timeout{5s}.get() == 5000ms);
    CHECK(Timeout::violation(6s) == "value 6000ms: expected <= 5s");
    CHECK(AtLeastVar<one_tick>::requirement() == ">= 1[1/60]s");
    CHECK(vetted::describe_value(std::chrono::hours{2}) == "value 2h");
    CHECK(vetted::describe_value(90min) == "value 90min");
}

// ---------------------------------------------------------------------------
// 8. A class that has < and no <=>, as classes from before C++20 do
// ---------------------------------------------------------------------------

struct AnyValue {
    static constexpr bool passes(const auto&) { return true; }
    static std::string requirement() { return "anything"; }
};

struct Release {   // the operators are members
    int number;
    bool operator==(const Release& other) const { return number == other.number; }
    bool operator<(const Release& other) const { return number < other.number; }
};

template <typename T>
struct Box { T item; };   // the operators are templates, and < takes a T too
template <typename T>
bool operator==(const Box<T>& a, const Box<T>& b) { return a.item == b.item; }
template <typename T>
bool operator<(const Box<T>& a, const Box<T>& b) { return a.item < b.item; }
inline bool operator<(const Box<int>& a, int b) { return a.item < b; }
inline bool operator<(int a, const Box<int>& b) { return a < b.item; }

struct Unordered { int x; bool operator==(const Unordered& other) const { return x == other.x; } };
static_assert(!std::totally_ordered<Validated<Unordered, AnyValue>>);

template <typename T>
void test_order(T one, T two) {
    using V = Validated<T, AnyValue>;
    const V a{one}, b{two};
    CHECK(a < b && !(b < a) && b > a && a <= b && a <= a && b >= a && a == a && a != b);
    CHECK(a < two && one < b && b > one && two > a && !(a < one));   // a plain T on either side
    CHECK(a < Validated<T, AnyValue, AnyValue>{two});
    std::vector<V> list{b, a};
    std::sort(list.begin(), list.end());
    CHECK(list.front() == a);
    CHECK(std::map<V, int>{{b, 2}, {a, 1}}.begin()->second == 1);
}

void test_order_without_three_way() {
    test_order(Release{1}, Release{2});
    test_order(Box<int>{1}, Box<int>{2});
    const Validated<Box<int>, AnyValue> box{Box<int>{5}};
    CHECK(box < 6 && 4 < box && box > 4 && !(box < 5));
    // A struct with one as a member.
    struct Entry { Validated<Release, AnyValue> release; auto operator<=>(const Entry&) const = default; };
    CHECK(Entry{Validated<Release, AnyValue>{Release{1}}} < Entry{Validated<Release, AnyValue>{Release{2}}});
    // A type with <=> keeps its own.
    static_assert(std::same_as<decltype(Validated<double, Finite>{1.0} <=> 2.0), std::partial_ordering>);
    static_assert(std::same_as<decltype(Validated<std::string, NonEmpty>{"a"} <=> "b"), std::strong_ordering>);
}

// ---------------------------------------------------------------------------
// 9. A wrong IPv4 address is not a hostname, and a web URL has a host
// ---------------------------------------------------------------------------

template <typename Rule>
constexpr bool all_pass(auto... texts) { return (Rule::passes(texts) && ...); }
template <typename Rule>
constexpr bool all_fail(auto... texts) { return (!Rule::passes(texts) && ...); }

using HostOrIp = AnyOf<Hostname, IpAddress>;
static_assert(all_fail<HostOrIp>("192.168.1.999", "256.256.256.256", "1.2.3", "127.1", "12345", "0x7F.1", "a.0x", "a.0X1f"));
static_assert(all_pass<HostOrIp>("192.168.1.99", "::1", "localhost", "3com.com", "1.2.3.4.example.org", "10gbe", "a.0xyz", "0x1.a"));
static_assert(all_fail<Hostname>("192.168.1.99"));   // an address is not a name
static_assert(all_fail<EmailAddress>("a@1.2.3.4", "a@b.1") && all_pass<EmailAddress>("a@b.co", "a@1.2.3.4.co"));

static_assert(all_fail<Url>("https://", "http:///x", "https://:80", "https://user@", "https://user@:80/", "HTTPS://?q", "http:x", "https:/x/y"));
static_assert(all_pass<Url>("https://a", "http://a:80/x?y#z", "HTTP://user:pw@[::1]:80", "https://a/@", "https://a?x=//"));
static_assert(all_pass<Url>("file:///x", "mailto:a@b.c", "urn:x", "httpx:x", "ftp://", "shttp:x"));   // other schemes

// ---------------------------------------------------------------------------
// 10. A conversion does not lose the rule Secret by itself
// ---------------------------------------------------------------------------

using Text = Validated<std::string, SizeAtLeast<8>>;
using LongPassword = Password::With<SizeAtLeast<12>>;
static_assert(!std::is_convertible_v<Password, Text> && std::is_constructible_v<Text, Password>);
static_assert(std::is_convertible_v<LongPassword, Password> && !std::is_convertible_v<LongPassword, Text>);
static_assert(std::is_convertible_v<Text::With<NonEmpty>, Text> && !std::is_convertible_v<Text, Password>);
// Common gives a type without Secret here, and Both gives one with it.
static_assert(!std::is_convertible_v<Password, Common<Password, Text>> && std::is_convertible_v<Both<Password, Text>, Password>);
static_assert(!std::is_convertible_v<Validated<int, Named<Secret, "x">, Positive>, Validated<int, Positive>>);

void test_secret_stays() {
    const Password password{"hunter2hunter2"};
    CHECK(Text{password}.get() == "hunter2hunter2" && Text::try_from(password).has_value());
    CHECK(Text::With<SizeAtMost<9>>::violation(password) == "value: expected of size <= 9");
    // A type with another T hides it too.
    using View = Validated<std::string_view, SizeAtMost<9>>;
    const std::string reason = "value: expected of size <= 9";
    CHECK(View::violation(password) == reason && View::violations(password) == std::vector{reason});
    CHECK(thrown([&] { return View{password}; }) == reason && !View::try_from(password));
    CHECK(Validated<double, AtMost<9.5>>::violation(Pin{123456}).value().starts_with("value: expected <= 9.5"));
#if defined(__cpp_lib_expected)
    CHECK(View::check(password).error() == reason);
#endif
}

// ---------------------------------------------------------------------------
// 11. A null C string fails. It does not stop the program.
// ---------------------------------------------------------------------------

template <typename V, typename Pointer>
void test_null_text() {
    const Pointer null = nullptr;
    const std::string reason = "value: expected not null";
    CHECK(!V::try_from(null) && V::violation(null) == reason && V::violations(null) == std::vector{reason});
    int rules = 0;
    V::for_each_violation(null, [&](auto rule) { rules += std::same_as<decltype(rule), NotNull> ? 1 : 100; });
    CHECK(rules == 1);
    try {
        const V value{null};
        CHECK(false);
    } catch (const std::invalid_argument& error) {
        CHECK(error.what() == reason);
    }
#if defined(__cpp_lib_expected)
    CHECK(V::check(null).error() == reason);
#endif
}

template <typename V>
void test_null_number() {
    char* const unset = nullptr;   // what std::getenv gives for a variable that is not set
    CHECK(!V::parse(unset) && V::parse_violation(unset) == "value: expected not null");
#if defined(__cpp_lib_expected)
    CHECK(V::parse_check(unset).error() == "value: expected not null");
#endif
}

bool is_absolute(const std::filesystem::path& path) { return path.is_absolute(); }
struct Label {
    std::string text;
    Label(const char* s) : text(s) {}
};
bool has_label(const Label& label) { return !label.text.empty(); }

// A nullptr does not compile, as for a std::string in C++23. A NULL or a 0 is a
// number, and it does not compile either.
template <typename V>
constexpr bool refuses_null = refuses<V, std::nullptr_t> && refuses<V, decltype(NULL)> && !requires { V::try_from(0); } &&
                              !requires { V::try_from(NULL); } && !requires { V{0}; } && !requires { V::violation(0); };
static_assert(refuses_null<Validated<std::string, NonEmpty>> && refuses_null<Validated<std::string_view, NonEmpty>>);
static_assert(refuses_null<Validated<std::wstring, NonEmpty>> && refuses_null<Validated<std::u16string_view, NonEmpty>>);
struct Digits {   // text that takes a number
    std::string text;
    Digits(int n) : text(std::to_string(n)) {}
    operator std::string_view() const { return text; }
};
static_assert(takes<Validated<Digits, NotBlank>, int>);
static_assert(takes<Validated<std::shared_ptr<int>, Secret>, std::nullptr_t> && takes<Validated<const char*, NotNull>, const char*>);

void test_null() {
    test_null_text<Validated<std::string, NonEmpty>, const char*>();
    test_null_text<Validated<std::string, NonEmpty>, char*>();
    test_null_text<Validated<std::string_view, Printable>, const char*>();
    test_null_text<Validated<std::string, Secret>, char*>();
    using Folder = Validated<std::filesystem::path, Satisfies<is_absolute, "an absolute path">>;
    test_null_text<Folder, const char*>();
    test_null_text<Folder, char*>();
    test_null_text<Validated<Label, Satisfies<has_label, "a label">>, const char*>();
    test_null_text<Validated<std::wstring, NonEmpty>, const wchar_t*>();
#if defined(__cpp_char8_t)
    test_null_text<Validated<std::u8string_view, Utf8>, const char8_t*>();
#endif
    test_null_text<Validated<std::u16string, NonEmpty>, char16_t*>();
    test_null_text<Validated<std::u32string_view, NonEmpty>, const char32_t*>();
    CHECK(Validated<std::wstring, SizeAtMost<3>>::try_from(L"ann") && !Validated<std::wstring, SizeAtMost<2>>::try_from(L"ann"));
    test_null_number<Quantity>();
    test_null_number<Validated<int, Secret>>();

    // Any other C string works as before, also at compile time.
    static_assert(Validated<std::string_view, NonEmpty>{"ann"} == "ann" && !Validated<std::string_view, NonEmpty>::try_from(""));
    CHECK(Quantity::parse("250") == Quantity{250} && !Quantity::parse(""));
#if defined(__cpp_lib_constexpr_charconv)
    static_assert(Quantity::parse("250") && !Quantity::parse(""));
#endif
    char buffer[] = "ann";
    CHECK(Folder::violation(buffer) == "value: expected an absolute path" && !Folder::try_from("ann"));
    const std::string root = std::filesystem::current_path().root_path().string();
    CHECK(Folder::try_from(root.c_str()).value().get() == std::filesystem::path(root));
    CHECK(Validated<std::string, NonEmpty>::try_from(buffer) == "ann");
    CHECK(Validated<std::string, NonEmpty, SizeAtMost<2>>::violations("ann") == std::vector<std::string>{"value \"ann\": expected of size <= 2"});
}

// ---------------------------------------------------------------------------
// 12. InVar in a long list: a set finds the value, and the message is short
// ---------------------------------------------------------------------------

int comparisons = 0;
struct CountingLess {
    bool operator()(int a, int b) const { ++comparisons; return a < b; }
};
struct AnyCase {   // "ABC" and "abc" are the same key
    static char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
    bool operator()(const std::string& a, const std::string& b) const {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                            [](char x, char y) { return lower(x) < lower(y); });
    }
};
std::set<int, CountingLess> many_ids;
std::vector<int> few_ids{1, 2, 3}, no_ids;
std::set<double> gains{1.0, 2.0};
std::set<unsigned> counters{4294967295u};
std::set<std::string, AnyCase> names{"abc"};
std::set<std::string, std::less<>> tags{"new", "hot"};

void test_long_list() {
    for (int i = 0; i < 10000; ++i) many_ids.insert(100000 + i);
    using Id = Validated<int, InVar<many_ids>>;
    comparisons = 0;
    CHECK(Id::try_from(109999) && !Id::try_from(5) && comparisons < 100);
    const std::string reason = Id::violation(5).value();
    CHECK(reason.starts_with("value 5: expected one of {100000 100001 ") && reason.ends_with(" ... (10000 values)}"));
    CHECK(reason.size() < 600);
    CHECK(InVar<few_ids>::requirement() == "one of {1 2 3}" && InVar<no_ids>::requirement() == "one of {}");

    // A set gives the same answer as a list does.
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(InVar<gains>::passes(1.0) && !InVar<gains>::passes(1.5) && !InVar<gains>::passes(nan));
    CHECK(!InVar<counters>::passes(-1) && InVar<counters>::passes(4294967295u) && InVar<counters>::passes(4294967295ll));
    CHECK(InVar<names>::passes(std::string("abc")) && !InVar<names>::passes(std::string("ABC")));
    CHECK(InVar<tags>::passes(std::string_view("new")) && !InVar<tags>::passes(std::string_view("old")));
    CHECK(InVar<tags>::passes("hot") && NotInVar<tags>::passes("old"));
}

// ---------------------------------------------------------------------------
// 13. A pointer is not a bool, so the text "false" does not become true
// ---------------------------------------------------------------------------

constexpr bool is_true(bool b) { return b; }
using Accepted = Validated<bool, Satisfies<is_true, "accepted">>;

static_assert(refuses<Accepted, const char*> && refuses<Accepted, char*> && refuses<Accepted, const char (&)[6]>);
static_assert(refuses<Accepted, int*> && refuses<Accepted, bool (*)(bool)> && refuses<Accepted, int Accepted::*>);
static_assert(refuses<Accepted, Validated<int*, NotNull>> && refuses<Accepted, Validated<const char*, NotNull>>);
static_assert(takes<Accepted, bool> && takes<Accepted, int> && takes<Accepted, double> && takes<Accepted, std::atomic<bool>&>);
static_assert(takes<Accepted, std::true_type> && takes<Accepted, std::vector<bool>::reference>);
static_assert(takes<Accepted, Validated<bool>> && takes<Accepted, Validated<int, Positive>>);
static_assert(Accepted::try_from(1) && !Accepted::try_from(2) && !Accepted::try_from(0.5) && !Accepted::try_from(false));

// ---------------------------------------------------------------------------
// 14. A float compares with a double limit as a float
// ---------------------------------------------------------------------------

// True if a float with the value of the limit gets the right answer from each
// rule. The nearest float can be below the limit (0.7) or above it (0.8).
template <double Limit>
constexpr bool float_limit() {
    constexpr float at = static_cast<float>(Limit);
    constexpr float step = 1e-3f;
    return AtMost<Limit>::passes(at) && AtLeast<Limit>::passes(at) && In<Limit, 5.0>::passes(at) &&
           !LessThan<Limit>::passes(at) && !GreaterThan<Limit>::passes(at) && !NotIn<Limit, 5.0>::passes(at) &&
           !AtMost<Limit>::passes(at + step) && !AtLeast<Limit>::passes(at - step) && !In<Limit>::passes(at + step) &&
           LessThan<Limit>::passes(at - step) && GreaterThan<Limit>::passes(at + step);
}
template <int... N>
constexpr bool float_limits(std::integer_sequence<int, N...>) { return (float_limit<(N - 100) / 100.0>() && ...); }
static_assert(float_limits(std::make_integer_sequence<int, 201>{}));   // -1.00, -0.99, ... 1.00

// A limit that a float cannot hold, or that is wider than the value.
constexpr float huge = std::numeric_limits<float>::max(), inf = std::numeric_limits<float>::infinity();
static_assert(AtMost<1e300>::passes(huge) && !AtMost<1e300>::passes(inf) && AtLeast<-1e300>::passes(-huge));
static_assert(!AtLeast<1e300>::passes(huge) && !AtMost<-1e300>::passes(-huge) && !In<1e300>::passes(inf));
static_assert(AtMost<std::numeric_limits<double>::infinity()>::passes(inf));
static_assert(!AtMost<0.8>::passes(0.80000001) && !AtLeast<0.8>::passes(0.79999999));   // a double as before
static_assert(AtMost<0.8f>::passes(0.8) && !In<0.8f>::passes(0.8) && AtMost<0.8L>::passes(0.8));
static_assert(Validated<float, AtMost<1000>, In<1, 2>>::try_from(1) && Validated<int, AtMost<2.5f>>::try_from(2));   // no warning
static_assert(AtMost<2>::passes(2.0f) && !AtMost<2>::passes(2.5f) && AtMost<2.5>::passes(2) && !AtMost<2.5>::passes(3));

double max_volume = 0.8;
std::vector<double> gain_steps{0.1, 0.25};

void test_float_limits() {
    using Volume = Validated<float, Finite, Between<0.0, 0.8>>;
    CHECK(Volume::try_from(0.8f) && !Volume::try_from(0.9f) && Volume{0.8f}.get() == 0.8f);
    CHECK(Volume::violation(0.81f).value().starts_with("value 0.81"));
    CHECK(!AtMost<0.8>::passes(std::numeric_limits<float>::quiet_NaN()));   // GCC 11 cannot do this at compile time
    CHECK(Validated<float, AtMostVar<max_volume>>::try_from(0.8f) && !Validated<float, GreaterThanVar<max_volume>>::try_from(0.8f));
    CHECK(Validated<float, InVar<gain_steps>>::try_from(0.1f) && !Validated<float, InVar<gain_steps>>::try_from(0.2f));
    CHECK(Validated<std::vector<float>, Each<Between<0.0, 0.8>>>::try_from({0.0f, 0.8f}));
}

// An integer and a floating-point number compare by value. The operators round the
// integer first, so a float of INT_MAX + 1 was <= INT_MAX, and the cast to an int
// after the check was undefined behavior.
constexpr int int_max = std::numeric_limits<int>::max();
constexpr int64_t two53 = int64_t{1} << 53;
using Pixels = Validated<float, Between<0, int_max>>;
static_assert(!Pixels::try_from(2147483648.0f) && Pixels::try_from(2147483520.0f) && Pixels::try_from(0.5f) && !Pixels::try_from(-0.5f));
static_assert(!Validated<int64_t, AtMost<9007199254740992.0>>::try_from(two53 + 1) && Validated<int64_t, AtMost<9007199254740992.0>>::try_from(two53));
static_assert(Validated<float, LessThan<16777217>>::try_from(16777216.0f) && !Validated<float, In<16777217>>::try_from(16777216.0f));
static_assert(LessThan<-9007199254740992.0>::passes(-two53 - 1) && !LessThan<-9007199254740992.0>::passes(-two53) && GreaterThan<-1e300>::passes(-1.0f));
static_assert(GreaterThan<-1e300>::passes(std::numeric_limits<int64_t>::min()) && !AtLeast<0.5>::passes(uint64_t{0}) && AtLeast<0.5>::passes(uint64_t{1}));
static_assert(NotIn<int_max>::passes(2147483648.0f) && LessThan<std::numeric_limits<uint64_t>::max()>::passes(1e19) && !AtMost<std::numeric_limits<uint64_t>::max()>::passes(18446744073709551616.0));

// A validated number in a list is the number that it holds.
using Ratio = Validated<float, Finite>;
using Third = Validated<double>;
using Count = Validated<int, NonNegative>;
const std::vector<Validated<char>> letters{Validated<char>{'a'}, Validated<char>{'b'}};
void test_validated_numbers() {
    CHECK(Validated<std::vector<Ratio>, Each<AtMost<0.8>>, Each<In<0.1, 0.8>>>::try_from({Ratio{0.8f}, Ratio{0.1f}}));
    const auto reason = Validated<std::vector<Third>, Each<AtMost<int_max>>>::violation({Third{2147483648.5}});
    CHECK(reason && reason->starts_with("element 0: value 2147483648.5") && reason->ends_with(": expected <= 2147483647"));
    CHECK(!Validated<std::vector<Third>, Each<Finite>>::try_from({Third{std::numeric_limits<double>::quiet_NaN()}}));
    CHECK(Validated<std::vector<Count>, Each<FitsIn<int8_t>>, Each<FitsInBits<7>>>::try_from({Count{127}}));
    CHECK((Validated<std::vector<Count>, Each<FitsIn<int8_t>>>::violation({Count{5}, Count{128}}) ==
           "element 1: value 128: expected representable in a signed 8-bit integer"));
    CHECK(Validated<char, InVar<letters>>::violation('c') == "value 'c': expected one of {'a' 'b'}");
    CHECK((Validated<std::vector<Validated<char>>, Each<In<'a'>>>::violation({Validated<char>{'b'}}) == "element 0: value 'b': expected one of {'a'}"));
}

// ---------------------------------------------------------------------------
// 15. GoogleTest does not print a secret. It calls PrintTo if it finds one.
// ---------------------------------------------------------------------------

template <typename V>
concept has_print_to = requires(const V& v, std::ostream* os) { PrintTo(v, os); };
static_assert(has_print_to<Password> && has_print_to<Pin> && has_print_to<Validated<std::vector<int>, Named<Secret, "x">>>);
static_assert(has_print_to<SecretName> && has_print_to<SecretCode> && has_print_to<AdminPassword> && has_print_to<AdminName>);
static_assert(!has_print_to<Quantity> && !has_print_to<Text> && !has_print_to<PlainName>);   // these print with <<
template <typename V>
void PrintTo(const V&, std::ostream* os) { *os << "from GoogleTest"; }   // it has a function like this one

// GCC said that the header has a variable that is not used, for a type with no rules.
void test_no_rules() {
    CHECK(Validated<uint16_t>::violations(70000).size() == 1 && Validated<uint16_t>::violations(7).empty());
}

void test_print_to() {
    std::ostringstream out;
    PrintTo(Password{"hunter2hunter2"}, &out);
    PrintTo(Pin{4711}, &out);
    PrintTo(SecretName{"hunter2"}, &out);
    CHECK(out.str() == "(secret)(secret)(secret)");
}

// ---------------------------------------------------------------------------
// 16. The text of a rule is escaped in a message. It can come from a config file.
// ---------------------------------------------------------------------------

std::string from_config = "a\n\"b";

void test_rule_text() {
    const std::string shown = R"("a\n\"b")";
    CHECK(StartsWithVar<from_config>::requirement() == "starting with " + shown);
    CHECK(EndsWithVar<from_config>::requirement() == "ending with " + shown);
    CHECK(ContainsVar<from_config>::requirement() == "containing " + shown);
    CHECK(OnlyCharsVar<from_config>::requirement() == "only characters from " + shown);
    CHECK(StartsWith<"a\n\"b">::requirement() == "starting with " + shown);
    CHECK(EndsWith<"a\n\"b">::requirement() == "ending with " + shown);
    CHECK(Contains<"a\n\"b">::requirement() == "containing " + shown);
    CHECK(OnlyChars<"a\n\"b">::requirement() == "only characters from " + shown);
    CHECK(StartsWith<"https://">::requirement() == R"(starting with "https://")");
}

// ---------------------------------------------------------------------------
// 17. Between needs its limits in order. vetted_reversed_limits_test.cc has the
//     types that do not compile. These do, and code still finds the two limits.
// ---------------------------------------------------------------------------

struct Version {   // the operators do not work at compile time
    int number;
    constexpr bool operator==(const Version&) const = default;
    bool operator<=(const Version& other) const { return number <= other.number; }
    bool operator>=(const Version& other) const { return number >= other.number; }
};

template <typename Rule>
constexpr int limits = 0;
template <auto Lo, auto Hi>
constexpr int limits<Between<Lo, Hi>> = 1;
template <std::size_t Lo, std::size_t Hi>
constexpr int limits<SizeBetween<Lo, Hi>> = 2;
static_assert(limits<Between<1, 2>> == 1 && limits<SizeBetween<1, 2>> == 2 && limits<AllOf<Positive, AtMost<2>>> == 0);

static_assert(Between<0, 0>::passes(0) && Between<-1, 5u>::passes(-1) && Between<0, 0.5>::passes(0.5) && SizeBetween<3, 3>::passes(std::string_view("abc")));
static_assert(Between<0.8, 0.8f>::passes(0.8) && Between<0.8f, 0.8>::passes(0.8f));

void test_limits() {
    CHECK(Between<Version{2}, Version{4}>::passes(Version{3}) && !Between<Version{2}, Version{4}>::passes(Version{5}));
}

// ---------------------------------------------------------------------------
// 18. The message of a rule made from other rules says what it means
// ---------------------------------------------------------------------------

void test_parts() {
    using OddEnd = AnyOf<Even, In<3>>;
    CHECK(Validated<int, Not<Between<0, 10>>>::violation(5) == "value 5: expected not (>= 0 and <= 10)");
    CHECK(Validated<int, AllOf<OddEnd, AtMost<10>>>::violation(12) == "value 12: expected (even, or one of {3}) and <= 10");
    CHECK(Not<OddEnd>::requirement() == "not (even, or one of {3})");
    CHECK((Not<AllOf<AnyOf<OddEnd>>>::requirement() == "not (even, or one of {3})"));
    CHECK((AllOf<Each<Between<0, 9>>, Sorted>::requirement() == "each element (>= 0 and <= 9) and sorted"));
    // No parentheses where the text is clear without them.
    CHECK((AnyOf<AllOf<MultipleOf<5>, AtMost<50>>, In<100>>::requirement() == "a multiple of 5 and <= 50, or one of {100}"));
    CHECK((AllOf<OddEnd>::requirement() == "even, or one of {3}" && AllOf<Even, Between<0, 9>>::requirement() == "even and >= 0 and <= 9"));
    CHECK((Not<Even>::requirement() == "not even" && Not<PortNumber>::requirement() == "not a port number 1..65535"));
    CHECK((Not<AllOf<Even>>::requirement() == "not even" && Not<AnyOf<Even>>::requirement() == "not even" && Each<Positive>::requirement() == "each element > 0"));
}

// A requirement() that returns another kind of text.
struct SmallPointer { static constexpr bool passes(int n) { return n < 5; } static const char* requirement() { return "small"; } };
struct SmallAuto    { static constexpr bool passes(int n) { return n < 5; } static constexpr auto requirement() { return "small"; } };
struct SmallView    { static constexpr bool passes(int n) { return n < 5; } static constexpr std::string_view requirement() { return "small"; } };
struct NoText       { static constexpr bool passes(int n) { return n < 5; } static int requirement() { return 5; } };
static_assert(!RuleFor<NoText, int> && RuleFor<SmallView, int>);

template <typename Small>
void test_requirement_type() {
    CHECK(Validated<int, Small>::violation(9) == "value 9: expected small" && Validated<int, Small>::violations(9).size() == 1);
    CHECK(Validated<int, Not<Small>>::violation(3) == "value 3: expected not small");
    CHECK(Validated<int, AnyOf<Small, In<7>>>::violation(9) == "value 9: expected small, or one of {7}");
    CHECK(Validated<int, AnyOf<In<7>, Small>>::violation(9) == "value 9: expected one of {7}, or small");
    CHECK(Validated<int, AllOf<Small, Even>>::violation(9) == "value 9: expected small and even");
    CHECK(Validated<int, AllOf<Even, AnyOf<Small, Small>>>::violation(9) == "value 9: expected even and (small, or small)");
    CHECK(Validated<int, Named<Small, "tiny">>::violation(9) == "value 9: expected tiny");
    CHECK(Either<Validated<int, Small>, Validated<int, Small, Even>>::violation(9) == "value 9: expected small, or small and even");
    using List = Validated<std::vector<int>, Each<Small>>;
    CHECK(List::violation({1, 9}) == "element 1: value 9: expected small");
    CHECK(List::violations(std::vector<int>(11, 9)).back() == "11 elements fail: expected small");
    CHECK(thrown([] { return Validated<int, Small>{9}; }) == "value 9: expected small");
}

// ---------------------------------------------------------------------------
// 19. A rule that does not fit T is an error at the `using` line
// ---------------------------------------------------------------------------

template <typename T, typename... Rules>
concept fit = requires { typename Validated<T, Rules...>; };

int limit = 5;
std::chrono::milliseconds timeout{5000};
// How many of the rules in the list take a T.
template <typename T, typename List>
constexpr std::size_t fitting = 0;
template <typename T, typename... Rules>
constexpr std::size_t fitting<T, std::tuple<Rules...>> = (std::size_t{fit<T, Rules>} + ...);
using WidthRules = std::tuple<FitsIn<int>, FitsInBits<8>, FitsInBitsVar<limit>>;
using IntegerRules = std::tuple<PowerOfTwo, Even, Odd, MultipleOf<5>, OnlyBits<1>, HasBits<1>,
                                MultipleOfVar<limit>, OnlyBitsVar<limit>, HasBitsVar<limit>>;
using NumberRules = std::tuple<Positive, NonNegative, NonZero, AtLeast<1>, AtMost<1>, LessThan<1>, GreaterThan<1>, Between<0, 1>, In<0, 1>, NotIn<0, 1>, Finite,
                               AtLeastVar<limit>, AtMostVar<limit>, LessThanVar<limit>, GreaterThanVar<limit>, BetweenVar<limit, limit>, InVar<few_ids>,
                               NotInVar<few_ids>, PortNumber>;
using ListRules = std::tuple<NonEmpty, SizeIs<1>, SizeAtLeast<1>, SizeAtMost<1>, SizeBetween<1, 2>, SizeIsVar<limit>, SizeAtLeastVar<limit>, SizeAtMostVar<limit>,
                             Each<Positive>, Each<NonEmpty>, Sorted, Unique, Utf8, NotNull>;
template <typename T>
constexpr bool every_list_rule = fitting<T, ListRules> == std::tuple_size_v<ListRules>;
template <typename T>
constexpr bool every_rule = every_list_rule<T> && fitting<T, NumberRules> == std::tuple_size_v<NumberRules>;
static_assert(fitting<std::string, NumberRules> == 0 && fitting<std::string, IntegerRules> == 0 && fitting<std::string, WidthRules> == 0);
static_assert(fitting<std::vector<int>, NumberRules> == 0 && fitting<std::array<int, 3>, NumberRules> == 0 && fitting<std::string_view, NumberRules> == 0);
static_assert(fitting<int, ListRules> == 0 && fitting<double, ListRules> == 0 && fitting<Validated<int>, ListRules> == 0);
static_assert(fitting<int, NumberRules> == std::tuple_size_v<NumberRules> && fitting<int, IntegerRules> == std::tuple_size_v<IntegerRules> && fitting<int, WidthRules> == 3);
static_assert(!fit<int, NotBlank> && !fit<int, Hostname> && !fit<int, StartsWith<"a">>);
// But only for a number, text and a list of these. A test of any other type can need
// a definition that comes later. So there every rule is good, until its first use.
struct NotYet;
template <typename T> struct NotYetBox;
template <typename T> struct Stack {
    using Filled = Validated<Stack, NonEmpty>;
    static constexpr bool all = every_list_rule<Stack> && every_rule<std::shared_ptr<Stack>>;
    std::vector<T> items;
    std::optional<Filled> filled() const { return Filled::try_from(*this); }
    bool empty() const { return items.empty(); }
};
static_assert(every_list_rule<NotYet> && every_list_rule<std::array<NotYet, 4>> && every_list_rule<NotYetBox<int>> && Stack<int>::all && every_rule<Label>);
enum class NotYetFlag { on = 1 };   // it can get an operator later
static_assert(fitting<Label, IntegerRules> == std::tuple_size_v<IntegerRules> && fitting<NotYetFlag, IntegerRules> == std::tuple_size_v<IntegerRules> && every_rule<NotYetFlag>);
static_assert(fit<NotYet, Not<Hostname>> && fit<std::vector<NotYet>, Each<Hostname>>);   // it can convert to a std::string_view
static_assert(every_rule<NotYet*> && every_rule<std::vector<NotYet>> && every_rule<std::map<int, NotYet>> && every_rule<std::vector<std::pair<int, NotYetBox<int>>>>);
static_assert(!fit<double, Even> && !fit<double, MultipleOf<5>> && !fit<double, OnlyBits<1>> && !fit<int*, Positive> && fit<int*, NonZero, NotNull>);
// Also inside another rule, and for the elements of a list.
static_assert(!fit<std::string, Not<Positive>> && !fit<std::string, AllOf<NonEmpty, Even>> && !fit<std::string, AnyOf<NonEmpty, Even>>);
static_assert(!fit<std::string, Named<Positive, "x">> && !fit<std::vector<int>, Each<NonEmpty>> && fit<std::vector<int>, Each<Positive>>);
static_assert(!fit<std::vector<std::string>, Each<Positive>> && fit<std::vector<std::string>, Each<Hostname>>);
constexpr bool is_even(int n) { return n % 2 == 0; }
static_assert(!fit<std::string, Satisfies<[](int n) { return n % 2 == 0; }, "even">>);
static_assert(!fit<std::string, Satisfies<is_even, "even">> && fit<int, Satisfies<is_even, "even">> && fit<Validated<int, Positive>, Satisfies<is_even, "even">>);
// A function with an int parameter gets a long or a double cut down to an int. So
// 4294967297 passed as a 1, and 100.9 as a 100.
struct SmallInt {
    static constexpr bool passes(const int& n) noexcept { return n < 100; }
    static std::string requirement() { return "< 100"; }
};
constexpr bool is_small(double n) { return n < 100; }
static_assert(fit<int, SmallInt> && fit<int16_t, SmallInt, Satisfies<is_even, "even">> && fit<bool, SmallInt> && fit<char, SmallInt>);
static_assert(!fit<int64_t, SmallInt> && !fit<unsigned, SmallInt> && !fit<double, SmallInt> && !fit<double, Not<SmallInt>> && !fit<int64_t, AnyOf<Even, SmallInt>>);
static_assert(!fit<int64_t, Satisfies<is_even, "even">> && !fit<double, Satisfies<[](const int& n) noexcept { return n % 2 == 0; }, "even">>);
static_assert(!fit<std::vector<double>, Each<SmallInt>> && !fit<std::vector<Validated<double>>, Each<SmallInt>> && fit<std::vector<Validated<int>>, Each<SmallInt>>);
static_assert(fit<int, Satisfies<is_small, "< 100">> && fit<float, Satisfies<is_small, "< 100">> && !fit<int64_t, Satisfies<is_small, "< 100">>);
static_assert(fit<int64_t, Satisfies<[](auto n) { return n % 2 == 0; }, "even">> && !fit<Validated<std::string>, Satisfies<is_even, "even">>);
// A character can go to a function with a character of another sign, as in <cctype>.
constexpr bool is_word(unsigned char c) { return c == '_' || (c >= 'a' && c <= 'z') || c >= 0xC0; }
constexpr bool is_wide_word(std::wint_t c) { return c >= L'a' && c <= L'z'; }
struct IsWord {
    static constexpr bool passes(unsigned char c) { return is_word(c); }
    static std::string requirement() { return "a letter or a _"; }
};
using Identifier = Validated<std::string_view, Each<Satisfies<is_word, "a letter or a _">>, Each<IsWord>, Each<Satisfies<[](unsigned char c) { return c != 0; }, "not 0">>>;
static_assert(fit<char, IsWord> && fit<Identifier, NonEmpty> && fit<std::wstring_view, Each<Satisfies<is_wide_word, "a letter">>>);
constexpr bool is_letter(char c) { return c >= 'a' && c <= 'z'; }
static_assert(fit<std::vector<uint8_t>, Each<Satisfies<is_letter, "a letter">>>);
#if defined(__cpp_char8_t)
static_assert(fit<std::u8string, Each<Satisfies<is_letter, "a letter">>>);
#endif
// A rule with overloads is not checked, because C++ can choose another one than the check.
struct AboveLimit {
    static constexpr bool passes(int n) { return n > 0; }
    static constexpr bool passes(int64_t n, int64_t least = 0) { return n > least; }
    constexpr bool operator()(int n) const { return n > 0; }
    constexpr bool operator()(int64_t n, int64_t least = 0) const { return n > least; }
    static std::string requirement() { return "above the limit"; }
};
static_assert(fit<int64_t, AboveLimit> && fit<int64_t, Named<AboveLimit, "above">> && fit<int64_t, Satisfies<AboveLimit{}, "above">>);
static_assert(Validated<int64_t, AboveLimit, Not<Not<AboveLimit>>, Satisfies<AboveLimit{}, "above">>::try_from(4294967296) &&
              !Validated<int64_t, AboveLimit>::try_from(-4294967295) && !Validated<int64_t, Satisfies<AboveLimit{}, "above">>::try_from(-4294967295));
static_assert(!fit<int, IsWord> && !fit<std::vector<int>, Each<IsWord>> && !fit<char, Satisfies<[](bool b) { return b; }, "true">>);
enum LargeId : int64_t {};
enum Paint { white, black };   // GCC and Clang store it as an unsigned, but an int has each one
constexpr bool is_big(unsigned n) { return n > 5; }
constexpr bool is_big_float(float n) { return n > 5; }
static_assert(!fit<LargeId, SmallInt> && fit<Weekday, SmallInt> && fit<Paint, SmallInt>);
static_assert(!fit<int, Satisfies<is_big, "> 5">> && fit<uint16_t, Satisfies<is_big, "> 5">>);
static_assert(!fit<double, Satisfies<is_big_float, "> 5">> && fit<float, Satisfies<is_big_float, "> 5">>);
static_assert(!fit<std::u32string, Each<Satisfies<is_letter, "a letter">>>);
constexpr bool is_ascii(char32_t c) { return c < 128; }
static_assert(!fit<int, Satisfies<is_ascii, "ASCII">> && fit<unsigned, Satisfies<is_ascii, "ASCII">> && fit<char, Satisfies<is_ascii, "ASCII">>);
constexpr bool is_dark(uint8_t n) { return n > 0; }
static_assert(fit<Paint, Satisfies<is_dark, "dark">> && !fit<LargeId, Satisfies<is_dark, "dark">>);
// A struct that inherits from a Validated compares with no warning about two ways.
struct Email : Validated<std::string, NonEmpty> { using Validated::Validated; };
static_assert(std::totally_ordered<Email> && std::totally_ordered_with<Email, std::string>);
bool in_order(const Email& a, const Email& b) { return a == a && a != b && a < b && a <= b && b > a && a == "a" && "a" == a && a < std::string("b"); }

// An explicit conversion to a smaller floating-point type gives no warning.
// (The tests build with -Wconversion.) The rules see the result.
static_assert(Validated<float, Finite>{Validated<double, Finite>{0.5}} == 0.5f && Validated<double, Positive>{Validated<long, Positive>{3}} == 3.0);
static_assert(!Validated<float, NonZero>::try_from(Validated<double, NonZero>{1e-60}));
// Bits of an enum class with operators of its own, and of two integers that do not
// have the same sign. (The tests build with -Wsign-conversion.)
using std::filesystem::perms;
using OwnerOnly = Validated<perms, OnlyBits<perms::owner_all>, HasBits<perms::owner_read>>;
static_assert(OwnerOnly::try_from(perms::owner_read) && !OwnerOnly::try_from(perms::owner_write) && !OwnerOnly::try_from(perms::all));
static_assert(OnlyBits<std::byte{0xF}>::passes(std::byte{3}) && !OnlyBits<std::byte{0xF}>::passes(std::byte{0x13}) && HasBits<std::byte{1}>::passes(std::byte{3}));
enum class Switch { on = 1 };
[[maybe_unused]] constexpr Switch operator&(Switch a, Switch b) { return static_cast<Switch>(static_cast<int>(a) & static_cast<int>(b)); }
static_assert(Validated<Switch, HasBits<Switch::on>>::try_from(Switch::on));   // it has no ~
static_assert(OnlyBits<7u>::passes(5) && !OnlyBits<7u>::passes(int64_t{-1}) && HasBits<4>::passes(4u) && HasBits<4u>::passes(-1));
static_assert(!OnlyBits<0xFFu>::passes(uint64_t{1} << 40) && HasBits<6>::passes(7u) && !HasBits<6>::passes(3u));

// A container with a signed size, as in Qt. (The tests build with -Wsign-compare.)
struct SignedList {
    std::ptrdiff_t count;
    constexpr std::ptrdiff_t size() const { return count; }
};
static_assert(Validated<SignedList, SizeAtLeast<2>, SizeAtMost<3>, SizeIs<3>>::try_from(SignedList{3}));
static_assert(NonEmpty::passes(SignedList{1}) && !NonEmpty::passes(SignedList{0}));   // it has no empty()
static_assert(!SizeAtLeast<2>::passes(SignedList{1}) && !SizeAtMost<3>::passes(SignedList{4}) && !SizeIs<3>::passes(SignedList{2}));

// Utf8 reads bytes. It cut a wchar_t or an int down to one.
static_assert(!fit<std::wstring, Utf8> && !fit<std::vector<int>, Utf8> && !fit<std::vector<double>, Utf8> && !fit<std::vector<bool>, Utf8>);
static_assert(fit<std::string, Utf8> && fit<std::span<const std::byte>, Utf8> && fit<std::vector<signed char>, Utf8> && fit<char[4], Utf8>);
static_assert(Validated<const char*, NotNull, Utf8>::try_from("h\u00e9") && !Validated<const char*, NotNull, Utf8>::try_from("\xE9"));
static_assert(fit<double, Positive, Finite, Between<0, 1>, In<1, 2>, AtMostVar<limit>> && fit<std::chrono::seconds, AtMostVar<timeout>>);
static_assert(fit<std::unique_ptr<int>, NotNull, AnyOf<NotNull, Not<NotNull>>, Named<NotNull, "x">, Secret, Tag<"x">>);

// A type with operators that are not const.
struct Meters {
    int count;
    constexpr bool operator>(int n) { return count > n; }
    constexpr int operator%(int n) { return count % n; }
};
static_assert(Validated<Meters, Positive, Even, Not<Odd>>::try_from(Meters{4}) && !Validated<Meters, Positive, Even>::try_from(Meters{3}));

// A type that is not complete at the `using` line.
struct NotYet {
    int count;
    constexpr int size() const { return count; }
};
static_assert(Validated<NotYet, NonEmpty>::try_from(NotYet{1}) && !Validated<NotYet, NonEmpty>::try_from(NotYet{0}));
struct Later;
using Checked = Validated<Later, Satisfies<[](const auto& later) { return (later.value > 0); }, "a value > 0">>;
inline constexpr auto has_value = [](const auto& later) { return later->value > 0; };
using LaterPtr = Validated<std::shared_ptr<const Later>, NotNull, Satisfies<has_value, "a value > 0">>;
struct LaterList { Validated<std::vector<LaterList>, Satisfies<[](const auto& list) { return list.size() < 2; }, "short">> list; };
bool two_or_more(Later later);
using TwoOrMore = Validated<Later, Satisfies<two_or_more, "2 or more">>;
struct Later { int value; };
bool two_or_more(Later later) { return later.value >= 2; }
static_assert(Checked::try_from(Later{1}) && !Checked::try_from(Later{0}));

// A type that has a list of itself is not complete either.
struct Node;
struct ValidNode {
    static bool passes(const Node& node);
    static std::string requirement() { return "a value >= 0"; }
};
struct Node {
    int value = 0;
    Validated<std::vector<Node>, SizeAtMost<2>, Each<ValidNode>, Each<Not<Not<ValidNode>>>, Each<AtMost<100>>, Each<Satisfies<[](const auto& node) { return node.value != 50; }, "not 50">>, Unique> children{std::vector<Node>{}};
    friend bool operator==(const Node& a, const Node& b) { return a.value == b.value; }
    friend bool operator<=(const Node& a, int n) { return a.value <= n; }
};
bool ValidNode::passes(const Node& node) { return node.value >= 0; }

// A type that has itself in a template. A std::pair<std::string, Json> has no
// definition inside Json, so the `using` line must not test it.
struct HasKey {
    static bool passes(const auto& member) { return !member.first.empty(); }
    static std::string requirement() { return "a key"; }
};
inline constexpr auto any_value = [](const auto&) { return true; };
struct Json {
    using Member = std::pair<std::string, Json>;
    std::shared_ptr<Validated<std::vector<Member>, SizeAtMost<2>, Each<HasKey>, Not<Not<Each<HasKey>>>, Unique>> list;
    std::shared_ptr<Validated<std::map<std::string, Json>, NonEmpty, Each<HasKey>>> map;
    std::shared_ptr<Validated<std::unordered_map<std::string, Json>, Each<Named<HasKey, "a key">>>> hash_map;
    std::shared_ptr<Validated<std::vector<std::optional<Json>>, Each<Satisfies<any_value, "any">>, Sorted>> optionals;
    std::shared_ptr<Validated<std::vector<std::array<Json, 2>>, Each<SizeIs<2>>>> arrays;
    std::shared_ptr<Validated<std::span<const Json>, Each<LessThan<5>>>> view;
    std::shared_ptr<Validated<std::shared_ptr<Member>, NotNull>> pointer;
    std::shared_ptr<Validated<Member, Satisfies<any_value, "any">>> member;
    friend auto operator<=>(const Json& a, const Json& b) { return a.list <=> b.list; }
    friend bool operator==(const Json& a, const Json& b) { return a.list == b.list; }
    friend bool operator<(const Json& a, int n) { return (a.list == nullptr ? 0 : 5) < n; }
};
// A template of your own that has itself, and a list with only the functions begin and end.
template <typename T> struct Tree {
    T value{};
    std::vector<Validated<std::shared_ptr<Tree>, NotNull>> children;
    std::shared_ptr<Validated<std::vector<Tree>, Unique>> others;
    friend bool operator==(const Tree& a, const Tree& b) { return a.value == b.value; }
};
int value_of(const Validated<std::shared_ptr<Tree<int>>, NotNull>& tree) { return tree->value; }
namespace lib {
struct List { int items[2]; };
const int* begin(const List& list) { return list.items; }
const int* end(const List& list) { return list.items + 2; }
}  // namespace lib

// A function or a rule that names a type with a Table in it. The compiler must not look
// into that type, because Table has no definition yet.
struct Table;
using Tables = std::map<std::string, Table>;
bool is_short(const Tables& tables);
struct IsShort {
    static bool passes(const Tables& tables);
    static std::string requirement() { return "short"; }
};
struct Table {
    std::shared_ptr<Validated<Tables, Satisfies<is_short, "short">>> by_function;
    std::shared_ptr<Validated<Tables, IsShort, Not<Not<IsShort>>, Satisfies<[](const Tables& tables) { return !tables.contains(""); }, "no empty key">>> by_rule;
};
bool is_short(const Tables& tables) { return tables.size() < 2; }
bool IsShort::passes(const Tables& tables) { return is_short(tables); }
template <typename T> struct Slot { T value; };
struct Texture;   // it never gets a definition here
using TextureSlot = Validated<Slot<Texture>*, NotNull>;
[[maybe_unused]] bool in_use(Slot<Texture>* slot) { return TextureSlot::try_from(slot).has_value(); }
[[maybe_unused]] Validated<Slot<Texture>*> widened(const TextureSlot& slot) { return slot; }

// A rule that comes later in the file, inside another rule.
struct IsPrime;
using ZeroOrPrime = Validated<int, AnyOf<In<0>, IsPrime>, Not<Not<AnyOf<IsPrime, In<0>>>>>;
using Primes = Validated<std::vector<int>, Each<Named<IsPrime, "a prime">>>;
struct IsPrime {
    static bool passes(int n) { return n == 2 || n == 3 || n == 5; }
    static std::string requirement() { return "a prime"; }
};

// GCC gave a warning for this in a type without rules: a variable that is not used.
static_assert(!Validated<int>::violation(Validated<int, Positive>{5}));

// A rule with a requirement() that returns `auto`, and a type that comes later.
template <typename Table>
struct KnownId {
    static bool passes(const auto& id) { return Table::has(id); }
    static auto requirement() { return "in the table " + Table::name(); }
};
struct Users;
using NewId = Validated<int, Not<KnownId<Users>>, AnyOf<Not<KnownId<Users>>, IsPrime>, Named<Not<KnownId<Users>>, "new">>;
struct Users {
    static bool has(int id) { return id == 7; }
    static std::string name() { return "users"; }
};

// A rule without a copy assignment. The `using` line stops a parameter that is too small there too.
struct Fixed {
    const int limit = 5;
    static bool passes(int n) { return n > 0; }
    static std::string requirement() { return "fixed"; }
};
static_assert(fit<int, Not<Fixed>> && !fit<long long, Not<Fixed>> && !fit<long long, AnyOf<Fixed, Positive>>);

// A rule that needs the definition of the element type, inside another rule.
template <typename T>
struct FitsPage {
    static_assert(sizeof(T) <= 4096);
    static bool passes(const std::vector<T>& list) { return list.size() < 2; }
    static std::string requirement() { return "of one page"; }
};
struct Page {
    int number = 0;
    std::shared_ptr<Validated<std::vector<Page>, Named<FitsPage<Page>, "one page">, Not<Not<FitsPage<Page>>>, AnyOf<FitsPage<Page>, NonEmpty>>> parts;
};

// A rule whose result is a bool only in a condition.
struct HasNegative {
    static std::optional<int> passes(const std::vector<int>& list) {
        for (int n : list) if (n < 0) return n;
        return std::nullopt;
    }
    static std::string requirement() { return "with a negative number"; }
};

// A rule for a node and everything under it. The rule uses itself.
struct Branch { int size; std::vector<Branch> parts; };
struct Sized {
    static constexpr bool passes(const auto& branch) { return branch.size > 0 && Each<Sized>::passes(branch.parts); }
    static std::string requirement() { return "sized"; }
};
// A rule whose result is a reference to its parameter.
struct NotZero {
    static constexpr const long& passes(const long& n) { return n; }
    static std::string requirement() { return "not zero"; }
};
static_assert(Validated<int, Not<Not<NotZero>>>::try_from(5) && !Validated<int, AllOf<NotZero, Positive>>::try_from(0));

// A template with no definition yet.
template <typename T> struct LaterBox;
struct Boxes { std::shared_ptr<Validated<std::vector<LaterBox<int>>, Each<LessThan<5>>>> list; };
template <typename T> struct LaterBox {
    T value;
    friend bool operator<(const LaterBox& box, int n) { return box.value < n; }
};

void test_recursive() {
    using List = decltype(Json::list)::element_type;
    CHECK(List::try_from({{"a", Json{}}}) && !List::try_from({{"a", Json{}}, {"a", Json{}}}));
    CHECK(List::violation({{"a", Json{}}, {"", Json{}}}) == "element 1: value: expected a key");
    CHECK(!decltype(Json::map)::element_type::try_from({{"", Json{}}}) && !decltype(Json::hash_map)::element_type::try_from({{"", Json{}}}));
    CHECK(decltype(Json::optionals)::element_type::try_from({std::nullopt, Json{}}) && decltype(Json::member)::element_type::try_from({"a", Json{}}));
    CHECK(!decltype(Json::pointer)::element_type::try_from(nullptr));
    CHECK(decltype(Json::arrays)::element_type::try_from({std::array<Json, 2>{}}));
    std::vector<Json> two(2);
    CHECK(decltype(Json::view)::element_type::try_from(two));
    two[1].list = std::make_shared<List>(std::vector<Json::Member>{});
    CHECK(!decltype(Json::view)::element_type::try_from(two));
    CHECK(decltype(Boxes::list)::element_type::try_from({LaterBox<int>{4}}) && !decltype(Boxes::list)::element_type::try_from({LaterBox<int>{5}}));
    CHECK(value_of(Validated<std::shared_ptr<Tree<int>>, NotNull>{std::make_shared<Tree<int>>(Tree<int>{4, {}, {}})}) == 4);
    CHECK(!Stack<int>{}.filled() && Stack<int>{{1}}.filled());
    const Tables one{{"a", Table{}}}, two_tables{{"a", Table{}}, {"b", Table{}}};
    CHECK(decltype(Table::by_function)::element_type::try_from(one) && !decltype(Table::by_function)::element_type::try_from(two_tables));
    CHECK(decltype(Table::by_rule)::element_type::try_from(one) && !decltype(Table::by_rule)::element_type::try_from(two_tables));
    using Parts = decltype(Page::parts)::element_type;
    CHECK(Parts::try_from(std::vector<Page>(1)) && !Parts::try_from(std::vector<Page>(2)));
    using NoNegative = Validated<std::vector<int>, Not<HasNegative>, AllOf<Not<HasNegative>, NonEmpty>>;
    CHECK(NoNegative::try_from({1, 2}) && !NoNegative::try_from({1, -2}));
    using AnyNegative = Validated<std::vector<std::vector<int>>, Each<HasNegative>, Each<AnyOf<HasNegative, Not<NonEmpty>>>>;
    CHECK(AnyNegative::try_from({{1, -2}}) && !AnyNegative::try_from({{1, 2}}));
    using Tree = Validated<Branch, Named<Sized, "sized">, Not<Not<Sized>>, AnyOf<Sized, AllOf<Sized>>>;
    CHECK(Tree::try_from(Branch{1, {Branch{2, {}}}}) && !Tree::try_from(Branch{1, {Branch{0, {}}}}));
    CHECK(NewId::violation(7) == "value 7: expected not in the table users" && NewId::try_from(8));
    CHECK(ZeroOrPrime::try_from(5) && !ZeroOrPrime::try_from(4) && Primes::try_from({2, 3}) && !Primes::try_from({2, 4}));
    using Positives = Validated<lib::List, Each<Positive>>;
    CHECK(Positives::try_from(lib::List{{1, 2}}) && !Positives::try_from(lib::List{{1, 0}}));
    using Queue = Validated<std::forward_list<int>, NonEmpty>;
    CHECK(Queue::try_from({1}) && !Queue::try_from({}));
    CHECK(in_order(Email{"a"}, Email{"b"}) && !in_order(Email{"b"}, Email{"a"}));
    CHECK(HasBitsVar<limit>::passes(7u) && OnlyBitsVar<limit>::passes(5u) && !OnlyBitsVar<limit>::passes(2u));   // limit is an int
    CHECK(TwoOrMore::try_from(Later{2}) && !TwoOrMore::try_from(Later{1}));
    CHECK(LaterPtr::try_from(std::make_shared<Later>(Later{7})) && !LaterPtr::try_from(std::make_shared<Later>(Later{0})));
    CHECK(decltype(LaterList::list)::try_from(std::vector<LaterList>{}));
    using Children = decltype(Node::children);
    const std::vector<Node> nodes{Node{1}, Node{2, Children{std::vector{Node{3}}}}};
    CHECK(Children::try_from(nodes) && !Children::try_from({Node{1}, Node{1}}));
    CHECK(Children::violation({Node{1}, Node{-2}}) == "element 1: value: expected a value >= 0");
}

// ---------------------------------------------------------------------------
// 22. NotNull inside another rule: the rules after it do not read a null pointer
// ---------------------------------------------------------------------------

struct Wallet { int cents = 5; };
struct RichWallet : Wallet {};
struct HasMoney {
    static constexpr bool passes(const auto& wallet) { return wallet->cents > 0; }   // reads through the pointer
    static std::string requirement() { return "with money"; }
};
using NamedNotNull = Named<NotNull, "a wallet">;

template <typename Pointer, typename... Rules>
void test_null_inside(const std::string& reason) {
    using V = Validated<Pointer, Rules..., HasMoney>;
    CHECK(!V::try_from(nullptr) && V::violation(nullptr) == reason && V::violations(nullptr) == std::vector{reason});
    int rules = 0;
    V::for_each_violation(nullptr, [&](auto) { ++rules; });
    CHECK(rules == 1);
    static RichWallet wallet;
    if constexpr (std::is_pointer_v<Pointer>) CHECK(V{&wallet}->cents == 5 && V{&wallet}.operator->() == &wallet);
    else CHECK(V{Pointer(new RichWallet)}->cents == 5);
}

template <typename From, typename To>
constexpr bool widens_to = std::is_convertible_v<Validated<From, NamedNotNull>, Validated<To, NamedNotNull>>;
static_assert(widens_to<Wallet*, const Wallet*> && widens_to<RichWallet*, Wallet*> && widens_to<std::shared_ptr<Wallet>, std::shared_ptr<const Wallet>>);
static_assert(!widens_to<const Wallet*, Wallet*> && !std::is_convertible_v<Validated<Wallet*, NotNull>, Validated<const Wallet*, NamedNotNull>>);
static_assert(!std::is_convertible_v<Validated<Wallet*, Named<HasMoney, "x">>, Validated<const Wallet*, Named<HasMoney, "x">>>);

// A null pointer passes these, so -> does not reach the object, and the rules after them run.
template <typename V>
constexpr bool reaches = requires(const V& v) { v->cents; };
static_assert(reaches<Validated<Wallet*, NamedNotNull>> && !reaches<Validated<Wallet*, Not<NotNull>>>);
static_assert(!reaches<Validated<Wallet*, AnyOf<NotNull, Secret>>> && !reaches<Validated<Wallet*, AnyOf<>>> && !reaches<Validated<Wallet*, Each<NotNull>>>);

// A std::function has no -> of its own, so the one of Validated reaches it.
static_assert(requires(const Validated<std::function<int()>, NamedNotNull>& f) { f->operator()(); });
static_assert(requires(const Validated<std::unique_ptr<int[]>, NamedNotNull>& p) { p->get(); p.get()[0]; });

// In C++20, a std::string_view compares with a nullptr, and reads through it. So NotNull does not take one.
template <typename T>
constexpr bool takes_not_null = RuleFor<NotNull, T> || RuleFor<Not<NotNull>, T> || RuleFor<AllOf<NotNull, NonEmpty>, T> ||
                                RuleFor<Each<NotNull>, std::vector<T>>;
static_assert(!takes_not_null<Validated<std::string_view, NonEmpty>> && !takes_not_null<Validated<std::wstring_view>>);
static_assert(!takes_not_null<std::string> && !takes_not_null<std::string_view> && !takes_not_null<std::wstring_view>);
static_assert(RuleFor<NotNull, const char*> && RuleFor<NotNull, std::function<int()>> && RuleFor<Each<NotNull>, std::vector<const char*>>);

// A handle of a program can have a has_value() too. It is not a std::optional.
struct Handle {
    int* p = nullptr;
    bool has_value() const { return p != nullptr; }
    int& value() const { return *p; }
    constexpr bool operator==(std::nullptr_t) const { return p == nullptr; }
};
static_assert(!NotNull::passes(Handle{}));

// Every function of the type.
}  // namespace
template class vetted::Validated<std::function<void()>, Named<NotNull, "a callback">>;
template class vetted::Validated<std::function<void()>, NotNull>;
namespace {

void test_not_null_inside() {
    test_null_inside<Wallet*, NamedNotNull>("value: expected a wallet");
    test_null_inside<const Wallet*, Named<NamedNotNull, "a full wallet">>("value: expected a full wallet");
    test_null_inside<std::shared_ptr<Wallet>, NamedNotNull>("value: expected a wallet");
    test_null_inside<std::unique_ptr<RichWallet>, AllOf<Secret, NotNull>>("value: expected a secret and not null");
    test_null_inside<Wallet*, AnyOf<NamedNotNull, AllOf<NotNull, HasMoney>>>("value: expected a wallet, or not null and with money");
    using Word = Validated<const char*, Named<NotNull, "set">, StartsWith<"a">>;
    CHECK(Word::violations(nullptr) == std::vector<std::string>{"value: expected set"} && Word::try_from("ann"));

    // If the pointer is not null, the rules after the one that fails run.
    Wallet empty{0};
    using Twice = Validated<Wallet*, AllOf<NotNull, HasMoney>, HasMoney>;
    CHECK(Twice::violations(&empty).size() == 2 && Twice::violations(nullptr).size() == 1);
    using Wallets = Validated<std::vector<const Wallet*>, Each<AllOf<NotNull, HasMoney>>>;
    CHECK(Wallets::violations({nullptr, &empty}).size() == 2);
    using Null = Validated<Wallet*, Not<NotNull>, Named<Not<NotNull>, "no wallet">>;
    CHECK(Null::violations(&empty).size() == 2 && Null::try_from(nullptr));
}

// ---------------------------------------------------------------------------
// 23. OnlyChars compares characters, and not the bytes of a character
// ---------------------------------------------------------------------------

inline constexpr std::string_view accents = "a\u00e9\u20ac";   // the bytes 61, C3 A9 and E2 82 AC

template <typename Rule>
void test_only_characters() {
    static_assert(Rule::passes("") && Rule::passes("a\u20ac\u00e9a") && !Rule::passes("b"));
    static_assert(!Rule::passes("\u00c2") && !Rule::passes("a\u00ac"));                      // C3 82 and C2 AC
    static_assert(!Rule::passes("\xC3") && !Rule::passes("\xA9\xC3") && !Rule::passes("a\xE2\x82"));   // not whole characters
    static_assert(Rule::passes("\u00e9") && !Rule::passes("\u00e9\xA9") && !Rule::passes("\U0001F600"));
}

void test_only_chars() {
    test_only_characters<OnlyChars<"a\u00e9\u20ac">>();
    test_only_characters<OnlyCharsVar<accents>>();
    CHECK(OnlyChars<"abc">::passes("cab") && !OnlyChars<"abc">::passes("cab\u00e9") && !OnlyChars<"">::passes("a") && OnlyChars<"">::passes(""));
    static_assert(OnlyChars<"\xE9">::passes("\xE9\xE9") && !OnlyChars<"\xE9">::passes("\u00e9"));   // Latin-1 text
    CHECK(Validated<std::string, OnlyChars<"\u00e9">>::violation("\u00a9") == "value \"\u00a9\": expected only characters from \"\u00e9\"");
}

// ---------------------------------------------------------------------------
// 24. A bool in a message is true or false, and not 1 or 0
// ---------------------------------------------------------------------------

struct OneItem { operator int() const { return 1; } explicit operator bool() const { return true; } };
inline std::atomic<bool> required{true};
inline std::vector<bool> allowed_flags{true};

void test_bool() {
    using Terms = Validated<bool, In<true>>;
    CHECK(Terms::violation(false) == "value false: expected one of {true}" && Terms::violation(0) == "value false: expected one of {true}");
    CHECK(Terms::violation(2) == "value 2: expected 0 or 1");
    CHECK(Validated<bool, NotIn<true>>::violation(true) == "value true: expected not one of {true}");
    CHECK(Validated<bool, AtLeastVar<required>>::violation(false) == "value false: expected >= true");
    CHECK(Validated<bool, InVar<allowed_flags>>::violation(false) == "value false: expected one of {true}");
    CHECK(Validated<std::vector<bool>, Each<In<true>>>::violation({true, false}) == "element 1: value false: expected one of {true}");
    // Not for a number, or for a class that has one
    CHECK(detail::to_text(1) == "1" && detail::to_text(OneItem{}) == "1" && detail::to_text(std::integral_constant<int, 1>{}) == "1");
}

// ---------------------------------------------------------------------------
// 25. InVar with a plain array. It did not compile with MSVC.
// ---------------------------------------------------------------------------

inline constexpr int shirt_sizes[] = {38, 40, 42};
inline constexpr const char* shirt_colors[] = {"red", "blue"};
inline int open_doors[] = {7};

static_assert(InVar<shirt_sizes>::passes(40) && !InVar<shirt_sizes>::passes(41) && NotInVar<shirt_sizes>::passes(41));

void test_array() {
    using ShirtSize = Validated<int, InVar<shirt_sizes>>;
    CHECK(ShirtSize::try_from(42) && ShirtSize::violation(41) == "value 41: expected one of {38 40 42}");
    CHECK(Validated<std::string, InVar<shirt_colors>>::violation("pink") == "value \"pink\": expected one of {\"red\" \"blue\"}");
    CHECK(Validated<int, NotInVar<open_doors>>::violation(7) == "value 7: expected not one of {7}");
    open_doors[0] = 8;
    CHECK(Validated<int, NotInVar<open_doors>>::try_from(7));
}

// ---------------------------------------------------------------------------
// 26. A char for a function that takes an unsigned char, and a float for one that takes a
// double. The header gave a warning with -Wsign-conversion and -Wdouble-promotion.
// ---------------------------------------------------------------------------

struct IsLight {
    static constexpr bool passes(double kilograms) { return kilograms < 2.5; }
    static std::string requirement() { return "light"; }
};

void test_other_parameter() {
    using Initial = Validated<char, IsWord, Satisfies<is_word, "a letter">, AllOf<IsWord>, AnyOf<IsWord>, Not<Not<IsWord>>, Named<IsWord, "a letter">>;
    CHECK(Initial::try_from('a') && Initial{'z'} == 'z' && !Initial::try_from('!'));
    CHECK(Initial::violations('!').size() == 6 && Validated<char, NonZero>{Validated<char, NonZero, IsWord>{'a'}} == 'a');
    CHECK((Validated<char, NonZero, IsWord>::try_from(Validated<char, NonZero>{'!'}) == std::nullopt));
    CHECK(Identifier::try_from("abc") && Identifier::violations("a!").size() == 2);
    using Weight = Validated<float, IsLight, Satisfies<is_small, "< 100">>;
    CHECK(Weight::try_from(1.5F) && Weight::violations(3.0F).size() == 1);
}

// ---------------------------------------------------------------------------
// 27. FitsInBitsVar with a variable that is not a plain number. It did not compile.
// ---------------------------------------------------------------------------

struct FieldWidth : Validated<int, Positive> { using Validated::Validated; };
enum OldWidth { kNibble = 4 };
inline Validated<int, Positive> field_bits{5};
inline std::atomic<Validated<int, Positive>> live_bits{Validated<int, Positive>{5}};
inline constexpr FieldWidth header_bits{5};
inline OldWidth old_bits = kNibble;

static_assert(FitsInBitsVar<header_bits>::passes(31) && !FitsInBitsVar<header_bits>::passes(32));

void test_bits() {
    using Field = Validated<int, FitsInBitsVar<field_bits>>;
    CHECK(Field::try_from(31) && Field::violation(32) == "value 32: expected representable in 5 bits");
    field_bits = Validated<int, Positive>{6};
    CHECK(Field::try_from(32) && !Field::try_from(64) && !Field::try_from(-1));
    CHECK((Validated<int, FitsInBitsVar<live_bits>>::violation(32) == "value 32: expected representable in 5 bits"));
    CHECK((Validated<int, FitsInBitsVar<old_bits>>::try_from(15) && !Validated<int, FitsInBitsVar<old_bits>>::try_from(16)));
}

// ---------------------------------------------------------------------------
// 28. A rule cannot change the value. try_from let it, so the text could be empty after
// NonEmpty.
// ---------------------------------------------------------------------------

struct SeesConst {
    static constexpr bool passes(std::string&) { return false; }
    static constexpr bool passes(const std::string&) { return true; }
    static std::string requirement() { return "const"; }
};

void test_const_value() {
    using Title = Validated<std::string, SeesConst>;
    using LongTitle = Validated<std::string, SeesConst, NonEmpty>;
    CHECK(Title::try_from("Ann") && Title{"Ann"} == "Ann" && !Title::violation("Ann"));
    CHECK(LongTitle::try_from(Title{"Ann"}) && !LongTitle::try_from(""));
}

// ---------------------------------------------------------------------------
// 29. In and InVar compare a C string with a list of names as text. They compared the
// addresses, so NotInVar accepted a name from its list. The other rules compare addresses.
// ---------------------------------------------------------------------------

struct TextLess {
    bool operator()(const char* a, const char* b) const { return std::string_view(a) < b; }
};
inline const char* const blocked[] = {"root", "admin"};
inline std::set<const char*> blocked_set{"root", "admin"};
inline std::set<const char*, TextLess> blocked_text_set{"root", "admin"};
inline std::map<const char*, int> blocked_map{{"root", 1}};
inline constexpr char red[] = "red", green[] = "green";
inline char buffer[] = {'a', 'b'}, other_buffer[] = {'a', 'b'};   // no '\0' at the end
inline std::vector<char*> buffers{buffer};
inline char pool[2][4] = {};
inline const char* first = buffer;
inline const char* last = buffer + 1;

template <auto& List>
void test_blocked() {
    const std::string name = "root", other = "rooT";   // at an address of their own
    using User = Validated<const char*, NotNull, NotInVar<List>>;
    CHECK(!User::try_from(name.c_str()) && User::try_from(other.c_str()) && !User::try_from(nullptr));
    CHECK(InVar<List>::passes(name.c_str()) && !InVar<List>::passes(other.c_str()));
}

void test_c_strings() {
    test_blocked<blocked>();
    test_blocked<blocked_set>();
    test_blocked<blocked_text_set>();
    test_blocked<blocked_map>();
    const std::string color = "red", part = "re";
    CHECK((In<red, green>::passes(color.c_str()) && !In<red, green>::passes(part.c_str()) && !NotIn<green, red>::passes(color.c_str())));
    char name[] = "root";
    CHECK(!NotInVar<blocked>::passes(+name) && !NotInVar<blocked_set>::passes(+name));

    // Buffers, and positions in one
    CHECK(InVar<buffers>::passes(+buffer) && !InVar<buffers>::passes(+other_buffer));
    char empty[4] = {};
    CHECK(InVar<pool>::passes(+pool[1]) && !InVar<pool>::passes(+empty));
    using Position = Validated<const char*, NotNull, BetweenVar<first, last>>;
    CHECK(Position::try_from(buffer + 1) && !Position::try_from(buffer + 2) && !Position::try_from(other_buffer));
    using Positions = Validated<std::vector<const char*>, Sorted, Unique>;
    CHECK(Positions::try_from({buffer, buffer + 1}) && !Positions::try_from({buffer + 1, buffer}) && !Positions::try_from({buffer, buffer}));
}

// ---------------------------------------------------------------------------
// 30. Sorted on a stream of characters, and on a list that gives each element only once
// ---------------------------------------------------------------------------

struct Once {   // reads numbers for a `for`, with no value_type
    std::istream* in;
    mutable int current = 0;
    struct End {};
    struct It {
        const Once* from;
        int operator*() const { return from->current; }
        It& operator++() {
            if (!(*from->in >> from->current)) from = nullptr;
            return *this;
        }
        bool operator!=(End) const { return from != nullptr; }
    };
    It begin() const { return ++It{this}; }
    End end() const { return {}; }
};

template <typename T>
struct Drain {   // gives an rvalue of each element
    std::vector<T>* list;
    struct It {
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;
        T* p;
        T&& operator*() const { return std::move(*p); }
        It& operator++() { ++p; return *this; }
        void operator++(int) { ++p; }
        bool operator==(const It&) const = default;
    };
    It begin() const { return {list->data()}; }
    It end() const { return {list->data() + list->size()}; }
};

template <typename It>
bool sorted_stream(const char* text) {
    std::istringstream in(text);
    return Sorted::passes(std::ranges::subrange<It>(It(in), It()));
}

struct Shape {   // a copy of a Shape alone gives another area
    virtual ~Shape() = default;
    virtual int area() const { return 0; }
    bool operator<(const Shape& other) const { return area() < other.area(); }
};
struct Square : Shape {
    int side;
    explicit Square(int s) : side(s) {}
    int area() const override { return side * side; }
};
struct Shapes {
    std::vector<std::unique_ptr<Shape>> list;
    struct It {
        const std::unique_ptr<Shape>* p;
        explicit It(const std::unique_ptr<Shape>* pointer) : p(pointer) {}   // no default constructor
        const Shape& operator*() const { return **p; }
        It& operator++() { ++p; return *this; }
        It operator++(int) { It old = *this; ++p; return old; }
        bool operator==(const It&) const = default;
    };
    It begin() const { return It(list.data()); }
    It end() const { return It(list.data() + list.size()); }
};

void test_sorted_stream() {
    using Characters = std::istreambuf_iterator<char>;
    using Numbers = std::istream_iterator<int>;
    CHECK((sorted_stream<Characters>("aabc") && !sorted_stream<Characters>("cba") && !sorted_stream<Characters>("aba")));
    std::istringstream up("1 2 2"), down("3 2 1");
    CHECK(Sorted::passes(Once{&up}) && !Sorted::passes(Once{&down}));
    std::vector<std::string> lines{"a long line that is not in the string itself", "b"};
    CHECK(Sorted::passes(Drain<std::string>{&lines}) && lines[0].size() == 44 && lines[1] == "b");
    Shapes shapes;
    shapes.list.push_back(std::make_unique<Square>(2));
    shapes.list.push_back(std::make_unique<Square>(1));
    CHECK(!Sorted::passes(shapes));
    std::vector<std::unique_ptr<int>> pointers(2);
    CHECK(Sorted::passes(Drain<std::unique_ptr<int>>{&pointers}));
    CHECK((sorted_stream<Numbers>("1 2 2 3") && !sorted_stream<Numbers>("1 3 2") && sorted_stream<Numbers>("")));
}

}  // namespace

int main() {
    test_not_representable();
    test_enum();
    test_mixed_types();
    test_read_out();
    test_moves();
    test_messages();
    test_safe_messages();
    test_character();
    test_durations();
    test_order_without_three_way();
    test_secret_stays();
    test_null();
    test_long_list();
    test_float_limits();
    test_print_to();
    test_no_rules();
    test_rule_text();
    test_limits();
    test_parts();
    test_requirement_type<SmallPointer>();
    test_requirement_type<SmallAuto>();
    test_requirement_type<SmallView>();
    test_recursive();
    test_validated_numbers();
    test_not_null_inside();
    test_only_chars();
    test_bool();
    test_array();
    test_other_parameter();
    test_bits();
    test_const_value();
    test_c_strings();
    test_sorted_stream();
    if (failures == 0) std::printf("regression tests passed (C++ %ld)\n", static_cast<long>(__cplusplus));
    return failures;
}
