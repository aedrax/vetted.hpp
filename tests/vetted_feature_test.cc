// Tests for the parts of Validated that make it work like its T. Same style as
// vetted_test.cc.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <concepts>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#if __has_include(<format>)
#include <format>
#endif
#if __cplusplus > 202002L && __has_include(<stdfloat>)
#include <stdfloat>
#endif

#include <vetted.hpp>

// To name a type here builds every member of it, so each one must be right for
// its T or have a `requires`.
template class vetted::Validated<int, vetted::Positive>;
template class vetted::Validated<double, vetted::Finite>;
template class vetted::Validated<const char*, vetted::NotNull>;
template class vetted::Validated<std::shared_ptr<const int>, vetted::NotNull>;
template class vetted::Validated<std::unique_ptr<const int>, vetted::NotNull>;
template class vetted::Validated<const int*, vetted::Named<vetted::NotNull, "a number">>;
template class vetted::Validated<std::unique_ptr<const int>, vetted::Named<vetted::NotNull, "a number">>;
template class vetted::Validated<std::string, vetted::NonEmpty>;
template class vetted::Validated<std::string, vetted::Secret>;
template class vetted::Validated<std::string_view, vetted::NonEmpty>;
template class vetted::Validated<std::vector<int>, vetted::NonEmpty>;

// Types with a text of their own for the messages.
namespace shop {

struct Size {
    int width, height;
    friend bool operator==(const Size&, const Size&) = default;
};
inline std::string describe_value(const Size& size) {
    return "size " + std::to_string(size.width) + "x" + std::to_string(size.height);
}
struct Coin {
    int cents;
    auto operator<=>(const Coin&) const = default;
};
// A function of a program with the name of one in the header. The messages must not call it.
enum class Paint { red, green, blue };
constexpr std::string_view to_text(Paint) { return "paint"; }
inline const std::vector<Paint> paints{Paint::red, Paint::green};
inline std::string describe_value(const Coin& coin) { return "value " + std::to_string(coin.cents) + " cents"; }
enum class Color { red, green, blue };
inline std::string describe_value(Color color) { return color == Color::blue ? "color blue" : "color"; }

}  // namespace shop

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
using Name     = Validated<std::string, NonEmpty>;
using Short    = Name::With<SizeAtMost<5>>;

// ---------------------------------------------------------------------------
// 1. Validated text compares, sorts and converts like text
// ---------------------------------------------------------------------------

std::size_t length(std::string_view text) { return text.size(); }

struct User {
    Name     name;
    Quantity orders;
    auto operator<=>(const User&) const = default;
};

// A T with its own comparison, and one with none.
struct Point { int x, y; friend bool operator==(Point, Point) = default; };
struct Opaque { int x; };
struct AnyValue {
    static constexpr bool passes(const auto&) { return true; }
    static std::string requirement() { return "anything"; }
};
static_assert(std::equality_comparable<Validated<Point, AnyValue>>);
static_assert(!std::totally_ordered<Validated<Point, AnyValue>>);
static_assert(!std::equality_comparable<Validated<Opaque, AnyValue>>);
static_assert(std::totally_ordered<Name> && std::totally_ordered<Quantity>);

// At compile time too.
using Code = Validated<std::string_view, Printable>;
static_assert(Code{"AB"} == "AB" && Code{"AB"} < Code{"B"} && "AB" == Code{"AB"});

void test_text() {
    const Name ann{"ann"}, bob{"bob"};
    CHECK(ann == Name{"ann"} && ann != bob && ann < bob && bob >= ann);
    CHECK(ann == "ann" && "ann" == ann && ann != "bob" && ann < "bob" && "bob" > ann);
    CHECK(ann == std::string("ann") && std::string_view("ann") == ann);
    // With other rules, and with a type that neither side converts to.
    CHECK(Short{"ann"} == ann && ann < Short{"bob"});
    CHECK(Validated<std::string, Printable>{"ann"} == ann);

    std::vector<Name> names{Name{"c"}, Name{"a"}, Name{"b"}};
    std::sort(names.begin(), names.end());
    CHECK(names.front() == "a" && names.back() == "c");
    std::ranges::sort(names, std::greater{});
    CHECK(names.front() == "c");
    CHECK(Sorted::passes(std::vector<Name>{Name{"a"}, Name{"b"}}));

    std::map<Name, int> ages{{Name{"ann"}, 30}};
    ages.emplace(Name{"bob"}, 40);
    CHECK(ages.size() == 2 && ages.at(Name{"ann"}) == 30);
    std::set<Name, std::less<>> known{Name{"ann"}};
    CHECK(known.contains("ann") && !known.contains("bob"));   // no Name to look one up

    CHECK(User{Name{"ann"}, Quantity{1}} < User{Name{"ann"}, Quantity{2}});
    CHECK(Validated<std::vector<int>, NonEmpty>{std::vector{1, 2}} == std::vector{1, 2});

    // With a std::optional or a std::expected on either side.
    const auto maybe = Name::try_from("ann");
    CHECK(ann == maybe && maybe == ann && bob != maybe && maybe != bob && maybe < bob && bob > maybe);
    CHECK(maybe == "ann" && Name::try_from("") == std::nullopt && ann != Name::try_from(""));
    CHECK(ann == std::optional<std::string>("ann") && std::optional<std::string>("ann") == ann);
#if defined(__cpp_lib_expected)
    CHECK(ann == Name::check("ann") && Name::check("ann") == ann && ann != Name::check(""));
#endif

    // A T that is a std::optional: two empty ones are equal, on either side.
    using Maybe = Validated<std::optional<int>, AnyValue>;
    const std::optional<int> none, three = 3;
    CHECK(Maybe{none} == none && none == Maybe{none} && Maybe{none} == Maybe{none} && three == Maybe{three});
    CHECK(Maybe{none} != three && three != Maybe{none} && none < Maybe{three} && Maybe{three} > none);

    // A function that takes a std::string_view, and the members of std::string
    // that take one.
    CHECK(length(ann) == 3);
    const std::string_view view = ann;
    CHECK(view.data() == ann.get().data());
    std::string text = "hi ";
    text += ann;
    CHECK(text == "hi ann" && text.find(ann) == 3);
    text = bob;
    std::string copy(bob), moved = Name{"cat"};
    CHECK(text == "bob" && copy == "bob" && moved == "cat");
    CHECK(Hostname::passes(ann));

    CHECK(Validated<Point, AnyValue>{Point{1, 2}} == Point{1, 2});

    // Numbers compare as before.
    CHECK(Quantity{5} == 5 && Quantity{5} < Quantity{6} && Quantity{5} == Validated<int, Positive>{5});
}

// ---------------------------------------------------------------------------
// 2. A pointer with the rule NotNull reads like a pointer
// ---------------------------------------------------------------------------

struct Account {
    int balance = 7;
    constexpr int twice() const { return balance * 2; }
};

template <typename V>
concept Dereferences = requires(const V& v) { *v; };
static_assert(Dereferences<Validated<Account*, NotNull>> && Dereferences<Validated<std::shared_ptr<int>, NotNull>>);
static_assert(!Dereferences<Validated<std::shared_ptr<int>, AnyValue>>);   // may be null
static_assert(!Dereferences<Validated<std::string, NonEmpty>>);

constexpr Account shared_account{};
constexpr Validated<const Account*, NotNull> at_compile_time{&shared_account};
static_assert(at_compile_time->balance == 7 && (*at_compile_time).twice() == 14);

void test_pointers() {
    Account account;
    const Validated<Account*, NotNull> raw{&account};
    CHECK(raw->balance == 7 && (*raw).twice() == 14);
    raw->balance = 8;   // the pointer is fixed, and the object is not
    CHECK(account.balance == 8);

    const Validated<std::shared_ptr<Account>, NotNull> shared{std::make_shared<Account>()};
    CHECK(shared->twice() == 14 && (*shared).balance == 7 && shared.get().use_count() == 1);

    // Without NotNull, and for a struct, -> reaches the T as before.
    const Validated<std::shared_ptr<Account>, AnyValue> maybe{nullptr};
    CHECK(maybe->use_count() == 0);
    CHECK(Validated<Point, AnyValue>{Point{1, 2}}->y == 2);

    // Ownership goes in and comes out.
    Validated<std::unique_ptr<Account>, NotNull> owner{std::make_unique<Account>()};
    const Account* const address = owner.get().get();
    CHECK(owner->balance == 7);
    const std::unique_ptr<Account> out = std::move(owner).take();
    CHECK(out.get() == address);
    CHECK(Name{"ann"}.take() == "ann" && Quantity{5}.take() == 5);
}

// ---------------------------------------------------------------------------
// 3. A fixed list of strings
// ---------------------------------------------------------------------------

using Level = Validated<std::string_view, InText<"debug", "info">>;
static_assert(Level{"info"} == "info" && !Level::try_from("inf") && !Level::try_from("") && !Level::try_from("INFO"));
static_assert(Validated<std::string_view, NotInText<"root", "admin">>::try_from("ann"));
static_assert(!Validated<std::string_view, NotInText<"root", "admin">>::try_from("root"));
static_assert(InText<"debug", "info">::values.size() == 2 && InText<"debug", "info">::values[1] == "info");

void test_text_list() {
    CHECK(Level::violation("loud") == "value \"loud\": expected one of {\"debug\" \"info\"}");
    CHECK(Validated<std::string, NotInText<"root">>::violation("root") == "value \"root\": expected not one of {\"root\"}");
}

// ---------------------------------------------------------------------------
// 4. std::hash and std::format
// ---------------------------------------------------------------------------

using Token  = Validated<std::string, Secret, NonEmpty>;
using KeyPin = Validated<int, Secret, Positive>;

template <typename V>
concept Streams = requires(std::ostream& os, const V& v) { os << v; };
static_assert(Streams<Name> && Streams<Quantity>);
static_assert(!Streams<Token> && !Streams<KeyPin>);   // an int would print through its conversion

template <typename V>
concept Hashes = requires(const V& v) { std::hash<V>{}(v); };
static_assert(Hashes<Name> && Hashes<Quantity> && !Hashes<Validated<Opaque, AnyValue>>);

void test_standard_library() {
    std::unordered_map<Name, int> ages{{Name{"ann"}, 30}};
    CHECK(ages.at(Name{"ann"}) == 30 && !ages.contains(Name{"bob"}));
    CHECK(std::unordered_set<Quantity>{Quantity{1}, Quantity{1}, Quantity{2}}.size() == 2);
    CHECK(std::hash<Name>{}(Name{"ann"}) == std::hash<std::string>{}("ann"));

    std::ostringstream out;
    out << Name{"ann"} << ' ' << Quantity{5};
    CHECK(out.str() == "ann 5");
#if defined(__cpp_lib_format)
    CHECK(std::format("{} {:>4} {:x}", Name{"ann"}, Quantity{5}, Quantity{255}) == "ann    5 ff");
    CHECK(std::format(L"{}", Quantity{5}) == L"5");
    CHECK(std::format("{:.2f}", Validated<double, Finite>{0.5}) == "0.50");
    static_assert(!std::is_default_constructible_v<std::formatter<Token>>);
    static_assert(!std::is_default_constructible_v<std::formatter<Validated<Opaque, AnyValue>>>);
#endif
}

// ---------------------------------------------------------------------------
// 5. Every failure, and the element that failed
// ---------------------------------------------------------------------------

using Messages = std::vector<std::string>;
using Username = Validated<std::string, SizeAtLeast<5>, OnlyChars<"abcdef">, StartsWith<"a">>;

struct FirstIsPositive {
    static constexpr bool passes(const int* p) { return *p > 0; }
    static std::string requirement() { return "a pointer to a positive number"; }
};

#if defined(__cpp_lib_constexpr_vector) && defined(__cpp_lib_constexpr_string)
static_assert(Quantity::violations(5).empty());
#endif

void test_all_failures() {
    CHECK(Username::violations("abcde").empty());
    CHECK(Username::violations("bz") == Messages{"value \"bz\": expected of size >= 5",
                                                "value \"bz\": expected only characters from \"abcdef\"",
                                                "value \"bz\": expected starting with \"a\""});
    using Slot = Validated<int16_t, Positive, MultipleOf<15>, AtMost<480>>;
    CHECK(Slot::violations(500) == Messages{"value 500: expected a multiple of 15", "value 500: expected <= 480"});
    CHECK(Slot::violations(70000) == Messages{"value 70000: expected representable in a signed 16-bit integer"});
    CHECK(Slot::violations(Validated<int, Positive>{500}).size() == 2);
    // Only the rules that the source did not prove.
    CHECK(Slot::violations(Validated<int16_t, MultipleOf<15>>{int16_t{-15}}) == Messages{"value -15: expected > 0"});
    // The rules after NotNull do not read through a null pointer.
    CHECK(Validated<const int*, NotNull, FirstIsPositive>::violations(nullptr) == Messages{"value: expected not null"});
    CHECK(Validated<std::string, Secret, SizeAtLeast<8>, Contains<"!">>::violations("hunter2") ==
          Messages{"value: expected of size >= 8", "value: expected containing \"!\""});
}

void test_element() {
    using Scores = Validated<std::vector<int>, NonEmpty, Each<Between<0, 100>>>;
    CHECK(Scores::violation({1, 2, 300}) == "element 2: value 300: expected >= 0 and <= 100");
    CHECK(Scores::violation({}) == "value: expected non-empty");
    using Grid = Validated<std::vector<std::vector<int>>, Each<Each<Positive>>>;
    CHECK(Grid::violation({{1}, {2, 3, 0}}) == "element 1: element 2: value 0: expected > 0");
    using Hosts = Validated<std::vector<std::string>, Each<Hostname>>;
    CHECK(Hosts::violation({"a.com", "b c"}) == "element 1: value \"b c\": expected a hostname");
    // violations() names each bad element. A long list gives ten, and the count.
    CHECK(Scores::violations({1, 300, 2, -5}) == Messages{"element 1: value 300: expected >= 0 and <= 100",
                                                          "element 3: value -5: expected >= 0 and <= 100"});
    CHECK(Grid::violations({{0}, {2}, {3, -1, -2}}) ==
          Messages{"element 0: element 0: value 0: expected > 0", "element 2: element 1: value -1: expected > 0",
                   "element 2: element 2: value -2: expected > 0"});
    const Messages many = Scores::violations(std::vector<int>(5000, -1));
    CHECK(many.size() == 11 && many[9] == "element 9: value -1: expected >= 0 and <= 100" &&
          many[10] == "5000 elements fail: expected >= 0 and <= 100");
    CHECK(Scores::violations(std::vector<int>(10, -1)).size() == 10 && Scores::violations({}).size() == 1);
    using Few = Validated<std::vector<int>, Unique, Each<Positive>, SizeAtMost<2>>;   // each rule still has its place
    CHECK(Few::violations({-1, -1, 5}) == Messages{"element 1: value -1: expected without duplicates", "element 0: value -1: expected > 0",
                                                   "element 1: value -1: expected > 0", "value: expected of size <= 2"});
    CHECK(Validated<std::vector<int>, Secret, Each<Positive>>::violations({-7, 1, -8}) ==
          Messages{"element 0: value: expected > 0", "element 2: value: expected > 0"});
    // A secret stays out of the message, on the list or on its elements.
    CHECK(Validated<std::vector<int>, Secret, Each<Positive>>::violation({-7}) == "element 0: value: expected > 0");
    CHECK(Validated<std::vector<KeyPin>, Each<AtMost<5>>>::violation({KeyPin{77}}) == "element 0: value: expected <= 5");
    CHECK(Validated<std::vector<int>, Named<Each<Positive>, "positive scores">>::violation({-7}) ==
          "value: expected positive scores");
}

// ---------------------------------------------------------------------------
// 6. A number as text
// ---------------------------------------------------------------------------

template <typename V>
concept Parses = requires { V::parse("1"); V::parse_violation("1"); };
static_assert(Parses<Quantity> && Parses<Validated<uint8_t>> && Parses<Validated<int8_t>>);
static_assert(!Parses<Name> && !Parses<Validated<bool>> && !Parses<Validated<char>>);
#if defined(__cpp_lib_constexpr_charconv)
static_assert(Quantity::parse("250") == Quantity{250} && !Quantity::parse("abc") && !Quantity::parse_violation("250"));
#endif

// A template, so that the compiler skips the body where std::from_chars does not
// read a double: libc++ before version 20.
template <typename Price>
void test_parse_fraction() {
    if constexpr (Parses<Price>) {
        CHECK(Price::parse("0.5") == Price{0.5} && Price::parse("1e3") == Price{1000.0});
        CHECK(!Price::parse("nan") && !Price::parse("inf") && !Price::parse("1e999") && !Price::parse("0,5"));
        CHECK(!Price::parse_violation("0.5") && Price::parse_violation("inf")->ends_with(": expected finite"));
        CHECK(Price::parse_violation("0,5") == "value \"0,5\": expected a number");
        CHECK(Price::parse_violation("1e999") == "value \"1e999\": expected a number that its type can hold");
    }
}

void test_parse() {
    CHECK(Quantity::parse("250") == Quantity{250});
    CHECK(!Quantity::parse("5000") && !Quantity::parse("0") && !Quantity::parse("-3"));   // a rule fails
    CHECK(!Quantity::parse("65537") && !Quantity::parse("99999999999999999999"));         // T cannot hold it
    for (const char* text : {"", " 5", "5 ", "+5", "5x", "0x10", "5.0", "abc", "-"}) CHECK(!Quantity::parse(text));
    CHECK(!Quantity::parse(std::string_view("5\0", 2)) && !Quantity::parse(std::string_view{}));
    CHECK(Validated<int, NonZero>::parse("-7") == Validated<int, NonZero>{-7});
    CHECK(Validated<int8_t>::parse("65").value().get() == 65);   // the number, not the character
    CHECK(!Validated<unsigned>::parse("-1"));
    test_parse_fraction<Validated<double, Finite, Positive>>();
}

void test_parse_reason() {
    CHECK(!Quantity::parse_violation("250"));
    CHECK(Quantity::parse_violation("5000") == "value 5000: expected <= 1000");
    CHECK(Quantity::parse_violation("abc") == "value \"abc\": expected a whole number");
    CHECK(Quantity::parse_violation("") == "value \"\": expected a whole number");
    CHECK(Quantity::parse_violation("2.5") == "value \"2.5\": expected a whole number");
    CHECK(Quantity::parse_violation("70000") == "value \"70000\": expected representable in a signed 16-bit integer");
    CHECK(Quantity::parse_violation("70000 items") == "value \"70000 items\": expected a whole number");
    CHECK(Validated<unsigned>::parse_violation("-1") == "value \"-1\": expected a whole number >= 0");
    // Text from outside: a line break is escaped, and long text is cut. A secret does not show.
    CHECK(Quantity::parse_violation("1\n2") == "value \"1\\n2\": expected a whole number");
    CHECK(Quantity::parse_violation(std::string(5000, '1'))->size() < 200);
    CHECK(KeyPin::parse_violation("12x4") == "value: expected a whole number");
    CHECK(KeyPin::parse_violation("99999999999") == "value: expected representable in a signed 32-bit integer");
    CHECK(KeyPin::parse_violation("-7") == "value: expected > 0");
#if defined(__cpp_lib_expected)
    CHECK(Quantity::parse_check("250") == Quantity{250} && Quantity::parse_check("abc").error() == Quantity::parse_violation("abc"));
    CHECK(Quantity::parse_check("5000").error() == "value 5000: expected <= 1000");
    CHECK(KeyPin::parse_check("12x4").error() == "value: expected a whole number");
#endif
}

// A number in another base.
template <typename V, int Base>
concept ParsesIn = requires { V::template parse<Base>("1"); V::template parse_violation<Base>("1"); };
static_assert(ParsesIn<Quantity, 2> && ParsesIn<Quantity, 16> && ParsesIn<Quantity, 36> && ParsesIn<Quantity, 10>);
static_assert(!ParsesIn<Quantity, 0> && !ParsesIn<Quantity, 1> && !ParsesIn<Quantity, 37> && !ParsesIn<Quantity, -16>);
static_assert(!ParsesIn<Validated<double>, 16> && !ParsesIn<Name, 16>);
// An argument that is not text. Clang 21 crashes here if there are two templates for text.
template <typename V, typename Text>
concept Reads = requires(const Text& text) { V::parse(text); } || requires(const Text& text) { V::parse_violation(text); } ||
                 requires(const Text& text) { V::template parse<16>(text); } || requires(const Text& text) { V::template parse_violation<16>(text); };
static_assert(!Reads<Quantity, int> && !Reads<Quantity, std::optional<std::string>> && !Reads<Quantity, Quantity>);
static_assert(!Reads<Validated<double>, double> && Reads<Quantity, char[3]> && Reads<Quantity, std::nullptr_t>);
enum class Pixel : uint8_t { red = 0x1F };

void test_parse_base() {
    using Color = Validated<uint32_t, AtMost<0xFFFFFFu>>;
    CHECK(Color::parse<16>("ff8800") == Color{0xFF8800u} && Color::parse<16>("FF8800") == Color{0xFF8800u} && Color::parse<2>("101") == Color{5u});
    CHECK(Validated<int>::parse<8>("0755") == Validated<int>{493} && Validated<int>::parse("0755") == Validated<int>{755});
    CHECK(Validated<int>::parse<16>("-1f") == Validated<int>{-31} && Validated<Pixel>::parse<16>("1f")->get() == Pixel::red);
    CHECK(!Color::parse<16>("0x1F") && !Color::parse<16>("fg") && !Color::parse<8>("8") && !Color::parse<16>("") && !Color::parse<16>("1ffffff"));
    CHECK(Color::parse_violation<16>("fg") == "value \"fg\": expected a whole number >= 0 in base 16");
    CHECK(Quantity::parse_violation<2>("12") == "value \"12\": expected a whole number in base 2");
    CHECK(Quantity::parse_violation<16>("ffff") == "value \"ffff\": expected representable in a signed 16-bit integer");
    CHECK(Quantity::parse_violation<16>("fff") == "value 4095: expected <= 1000" && !Quantity::parse_violation<16>("ff"));
    const char* const unset = nullptr;
    CHECK(!Color::parse<16>(unset) && Color::parse_violation<16>(unset) == "value: expected not null");
    CHECK(Color::parse<16>(std::string("ff")) == Color{255u} && Color::parse<16>(Name{"ff"}) == Color{255u} && !Color::parse_violation<16>(Name{"ff"}));
    CHECK(Color::parse_violation<16>(Validated<std::string, Secret>{"0x1F"}) == "value: expected a whole number >= 0 in base 16");
    CHECK(KeyPin::parse_violation<16>("12x4") == "value: expected a whole number in base 16");
    struct Whole : std::string {   // not up to the '\0' only
        using std::string::string;
        operator const char*() const { return c_str(); }
    };
    CHECK(!Color::parse<16>(Whole("1f\0z", 4)) && Color::parse<16>(Whole("1f")) == Color{31u});
    struct Digits { operator const char*() const { return "11"; } };
    CHECK(Color::parse<16>(Digits{}) == Color{17u} && Color::parse(Digits{}) == Color{11u} && Color::parse({"123", 2}) == Color{12u});
    // A pointer to the one for base 10 is as before.
    std::optional<Quantity> (*const parse)(std::string_view) = &Quantity::parse;
    CHECK(parse("250") == Quantity{250});
#if defined(__cpp_lib_expected)
    CHECK(Color::parse_check<16>("ff") == Color{255u} && Color::parse_check<16>("fg").error() == Color::parse_violation<16>("fg"));
    CHECK(Color::parse_check<16>(unset).error() == "value: expected not null" && Color::parse_check<16>(Name{"ff"}) == Color{255u});
#endif
}

// ---------------------------------------------------------------------------
// 7. A container and text read like their T
// ---------------------------------------------------------------------------

using Scores = Validated<std::vector<int>, NonEmpty, Each<Between<0, 100>>>;
using Matrix = Validated<std::array<int, 4>, NonEmpty>;
using Pins   = Validated<std::vector<int>, Secret, NonEmpty>;

static_assert(std::ranges::contiguous_range<const Scores> && std::ranges::sized_range<Scores>);
static_assert(std::ranges::contiguous_range<Name> && std::convertible_to<Scores, std::span<const int>>);
static_assert(std::ranges::bidirectional_range<Validated<std::set<int>, NonEmpty>>);

// No change to an element, because it can break a rule.
template <typename V>
concept Writes = requires(V& v) { v[0] = 1; } || requires(V& v) { *v.begin() = 1; } || requires(V& v) { *v.data() = 1; };
static_assert(!Writes<Scores> && !Writes<Matrix> && Writes<std::vector<int>>);
using Pixels = Validated<std::span<int>, NonEmpty>;
static_assert(!Writes<Pixels> && !std::ranges::range<Pixels> && Writes<std::span<int>>);
static_assert(!Writes<Validated<std::span<const int>, NonEmpty>> && !Writes<Validated<std::vector<int*>, NonEmpty>>);

// Not for a number, a pointer or a struct.
template <typename V>
concept HasSize = requires(const V& v) { v.size(); } || requires(const V& v) { v.begin(); } || requires(const V& v) { v.empty(); };
static_assert(HasSize<Scores> && !HasSize<Quantity> && !HasSize<Validated<Account*, NotNull>> && !HasSize<Validated<Point, AnyValue>>);

// Not for a secret. In C++23, std::format prints anything that has a begin and
// an end.
template <typename V>
concept Joins = requires(const V& v) { v + "!"; } || requires(const V& v) { "!" + v; } || requires(const V& v) { v + v; };
static_assert(!HasSize<Token> && !HasSize<Pins> && !std::ranges::range<Token> && !std::ranges::range<Pins>);
static_assert(Joins<Name> && !Joins<Token> && !Joins<Scores>);
#if defined(__cpp_lib_format)
template <typename V>
concept Formats = std::is_default_constructible_v<std::formatter<V>>;
static_assert(Formats<Name> && !Formats<Token> && !Formats<KeyPin> && !Formats<Pins>);
static_assert(!Formats<std::vector<Token>> && !Formats<Validated<std::vector<Token>, NonEmpty>>);
#endif

constexpr Matrix matrix{std::array{1, 2, 3, 4}};
static_assert(matrix[2] == 3 && matrix.size() == 4 && *matrix.begin() == 1 && !matrix.empty());

int sum(std::span<const int> list) {
    int total = 0;
    for (const int i : list) total += i;
    return total;
}

void test_container() {
    const Scores scores{std::vector{90, 70, 80}};
    int total = 0;
    for (const int score : scores) total += score;
    CHECK(total == 240 && sum(scores) == 240 && scores[1] == 70 && scores.size() == 3 && !scores.empty());
    CHECK(scores.data() == scores.get().data() && &scores[0] == scores.data());
    CHECK(std::ranges::max(scores) == 90 && std::size(scores) == 3 && std::ranges::find(scores, 80) != scores.end());
    int first = 0;
    for (const int score : Scores{std::vector{5, 6}}) first = first == 0 ? score : first;   // the loop keeps the temporary
    CHECK(first == 5);

    const Validated<std::vector<bool>, NonEmpty> flags{std::vector{true, false}};   // [] gives a value, not a reference
    CHECK(flags[0] && !flags[1]);
    // A list of validated text works with the rules for text and for size.
    CHECK(Each<SizeAtMost<3>>::passes(std::vector{Name{"ann"}, Name{"bob"}}));
    // A std::span<int> lets its holder change the elements. That needs get().
    std::array<int, 2> pixels{1, 2};
    const Pixels view{std::span<int>(pixels)};
    view.get()[0] = 7;
    CHECK(pixels[0] == 7 && view.size() == 2 && !view.empty());
    const Validated<std::span<const int>, NonEmpty> read_only{std::span<const int>(pixels)};
    CHECK(read_only[0] == 7 && sum(read_only) == 9 && read_only.data() == pixels.data());
#if defined(__cpp_lib_format_ranges)
    CHECK(std::format("{} {}", scores, Name{"ann"}) == "[90, 70, 80] ann");
#endif
}

void test_join() {
    const Name ann{"ann"};
    static_assert(std::same_as<decltype(ann + "!"), std::string>);
    CHECK(ann + "!" == "ann!" && "hi " + ann == "hi ann" && ann + '?' == "ann?" && std::string("hi ") + ann == "hi ann");
    CHECK(ann + ann == "annann" && ann + Short{"bob"} == "annbob" && "<" + ann + ">" == "<ann>");
    CHECK(ann[0] == 'a' && ann.size() == 3 && std::string(ann.begin(), ann.end()) == "ann" && ann->substr(1) == "nn");
}

// ---------------------------------------------------------------------------
// 8. Which rule failed
// ---------------------------------------------------------------------------

std::string code(auto) { return "invalid"; }
std::string code(NotNull) { return "missing"; }
std::string code(Positive) { return "not_positive"; }
template <auto Max>
std::string code(AtMost<Max>) { return "over_" + std::to_string(Max); }
template <typename U>
std::string code(FitsIn<U>) { return "out_of_range"; }

template <typename V>
Messages codes(const auto& value) {
    Messages list;
    V::for_each_violation(value, [&](auto rule) { list.push_back(code(rule)); });
    return list;
}

// It works at compile time, for a constant that fails too.
constexpr int count(int value) {
    int n = 0;
    Quantity::for_each_violation(value, [&](auto) { ++n; });
    return n;
}
static_assert(count(5) == 0 && count(5000) == 1 && count(-1) == 1 && count(70000) == 1);

void test_which_rule() {
    using Slot = Validated<int16_t, Positive, MultipleOf<15>, AtMost<480>>;
    CHECK(codes<Slot>(int16_t{30}).empty() && codes<Slot>(30L).empty());
    CHECK(codes<Slot>(int16_t{500}) == Messages{"invalid", "over_480"});
    CHECK(codes<Slot>(-15) == Messages{"not_positive"});
    // T cannot represent it, so the rules do not run.
    CHECK(codes<Slot>(70000) == Messages{"out_of_range"} && codes<Slot>(1.5) == Messages{"out_of_range"});
    // A std::atomic, and a Validated of another T.
    CHECK(codes<Slot>(std::atomic<int>{500}).size() == 2 && codes<Slot>(Validated<int, Positive>{500}).size() == 2);
    // Only the rules that the source did not prove.
    CHECK(codes<Slot>(Validated<int16_t, MultipleOf<15>>{int16_t{-15}}) == Messages{"not_positive"});
    // The rules after NotNull do not read through a null pointer.
    CHECK(codes<Validated<const int*, NotNull, FirstIsPositive>>(nullptr) == Messages{"missing"});
    CHECK(codes<Username>("bz").size() == Username::violations("bz").size());
    // The rule gives its own text.
    std::string text;
    Quantity::for_each_violation(5000, [&](auto rule) { text = rule.requirement(); });
    CHECK(text == "<= 1000");
}

// ---------------------------------------------------------------------------
// 9. A std::string_view for a type that holds a std::string
// ---------------------------------------------------------------------------

static_assert(std::is_constructible_v<Name, std::string_view> && !std::is_convertible_v<std::string_view, Name>);
static_assert(!std::is_constructible_v<Quantity, std::string_view> && !std::is_constructible_v<Scores, std::string_view>);

void test_from_view() {
    const std::string line = "ann,bobby tables,";
    const std::string_view view = line, ann = view.substr(0, 3), bobby = view.substr(4, 12), none = view.substr(17);
    CHECK(Name{ann} == "ann" && Name::try_from(ann) == Name{"ann"} && !Name::try_from(none));
    CHECK(!Short::violation(ann) && Short::violation(bobby) == "value \"bobby tables\": expected of size <= 5");
    CHECK(Short::violations(bobby).size() == 1 && Short::violations(ann).empty());
    CHECK(codes<Short>(bobby) == Messages{"invalid"} && codes<Short>(ann).empty());
    CHECK(std::optional<Name>(ann) == "ann" && std::vector<Name>(2, Name{ann}).back() == "ann");
    bool threw = false;
    try { static_cast<void>(Name{none}); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);

    // A Validated std::string_view too. It keeps a secret.
    using ViewToken = Validated<std::string_view, Secret>;
    CHECK(Name{Code{"AB"}} == "AB" && Name::try_from(Code{"AB"}) == "AB");
    CHECK(Short::violation(ViewToken{"hunter2"}) == "value: expected of size <= 5");
    CHECK(Short::violations(ViewToken{"hunter2"}) == Messages{"value: expected of size <= 5"});
    std::string message;
    try { static_cast<void>(Short{ViewToken{"hunter2"}}); } catch (const std::invalid_argument& e) { message = e.what(); }
    CHECK(message == "value: expected of size <= 5");
#if defined(__cpp_lib_expected)
    CHECK(Short::check(ann) == Short{"ann"} && Short::check(bobby).error() == Short::violation(bobby));
    CHECK(Short::check(ViewToken{"hunter2"}).error() == "value: expected of size <= 5");
#endif
}

// ---------------------------------------------------------------------------
// 10. Two types with the same rules that must not mix
// ---------------------------------------------------------------------------

using Length = Validated<int, Positive>;
using Width  = Length::With<Tag<"width">>;
using Height = Length::With<Tag<"height">>;

int area(Width width, Height height) { return width * height; }
static_assert(std::is_invocable_v<decltype(area), Width, Height> && !std::is_invocable_v<decltype(area), Height, Width>);
static_assert(!std::is_invocable_v<decltype(area), Length, Length>);
static_assert(std::is_convertible_v<Width, Length> && std::is_constructible_v<Height, Width>);
static_assert(std::is_same_v<Common<Width, Height>, Length> && sizeof(Width) == sizeof(int));
static_assert(Tag<"width">::name == "width");

void test_tag() {
    CHECK(area(Width{2}, Height{3}) == 6 && Height{Width{2}} == 2);
    CHECK(Width::violation(-1) == "value -1: expected > 0" && codes<Width>(-1) == Messages{"not_positive"});
    CHECK(Width::parse("4") == Width{4} && Tag<"width">::requirement() == "tagged \"width\"");
}

// ---------------------------------------------------------------------------
// 11. What docs/rules.md says about a type of your own and about time limits
// ---------------------------------------------------------------------------

constexpr bool is_wide(const shop::Size& size) { return size.width > size.height; }
using IsWide = Satisfies<is_wide, "wider than high">;
using Banner = Validated<shop::Size, IsWide>;

void test_own_text() {
    CHECK(Banner::violation(shop::Size{20, 30}) == "size 20x30: expected wider than high");
    CHECK(Validated<shop::Color, In<shop::Color::red>>::violation(shop::Color::blue) == "color blue: expected one of {0}");
    CHECK(Validated<std::vector<shop::Size>, Each<IsWide>>::violation({{3, 2}, {1, 2}}) ==
          "element 1: size 1x2: expected wider than high");
    CHECK(Banner::With<Secret>::violation(shop::Size{20, 30}) == "value: expected wider than high");
}

using namespace std::chrono_literals;
constexpr std::chrono::milliseconds no_wait = 0ms, max_wait = 5s;
using Timeout = Validated<std::chrono::milliseconds, GreaterThanVar<no_wait>, AtMostVar<max_wait>>;
constexpr Timeout connect_timeout{2s};
static_assert(connect_timeout == 2000ms && connect_timeout.get() + 1s == 3s && !Timeout::try_from(0s));

void test_time_limit() {
    CHECK(Timeout::violation(6s) == "value 6000ms: expected <= 5000ms" && Timeout::violation(0s) == "value 0ms: expected > 0ms");
}

// A limit that is a date, or a class of your own.
struct Version {
    int number;
    auto operator<=>(const Version&) const = default;
};
const std::chrono::sys_days launch{std::chrono::days{20000}};
const std::chrono::year_month_day launch_date{launch};
const std::chrono::steady_clock::time_point started{1s};
const std::vector<shop::Size> formats{{3, 2}, {4, 3}};

void test_limit_with_no_number() {
    CHECK((Validated<Version, AtMost<Version{5}>>::violation(Version{9}) == "value: expected <= (no text)"));
    CHECK((Validated<Version, In<Version{1}, Version{2}>>::violation(Version{9}) == "value: expected one of {(no text) (no text)}"));
    CHECK((Validated<shop::Coin, AtMost<shop::Coin{5}>>::violation(shop::Coin{9}) == "value 9 cents: expected <= 5 cents"));
    CHECK((Validated<shop::Paint, In<shop::Paint::red, shop::Paint::green>>::violation(shop::Paint::blue) == "value 2: expected one of {0 1}"));
    CHECK((Validated<shop::Paint, InVar<shop::paints>, AtMost<shop::Paint::red>>::requirement() == "one of {0 1} and <= 0"));
    CHECK(Validated<shop::Size, InVar<formats>>::violation(shop::Size{1, 1}) == "size 1x1: expected one of {size 3x2 size 4x3}");
    using Uptime = Validated<std::chrono::steady_clock::time_point, AtLeastVar<started>>;   // has no date
    CHECK(Uptime::violation(std::chrono::steady_clock::time_point{}) == "value: expected >= (no text)");
    using OrderDay = Validated<std::chrono::sys_days, AtLeastVar<launch>>;
    using OrderDate = Validated<std::chrono::year_month_day, AtLeastVar<launch_date>>;
    for (const auto& reason : {OrderDay::violation(std::chrono::sys_days{}), OrderDate::violation(std::chrono::sys_days{})}) {
#if defined(__cpp_lib_format)
        CHECK(reason == "value 1970-01-01: expected >= 2024-10-04");
#else
        CHECK(reason == "value: expected >= (no text)");
#endif
    }
}

// ---------------------------------------------------------------------------
// 12. NotBlank
// ---------------------------------------------------------------------------

static_assert(!NotBlank::passes("") && !NotBlank::passes(" ") && !NotBlank::passes(" \t\n\v\f\r"));
static_assert(NotBlank::passes("a") && NotBlank::passes(" a ") && NotBlank::passes("\xC2\xA0") && NotBlank::passes("\b"));

// The message also shows a number of the types in <stdfloat>.
void test_extended_float() {
#if defined(__cpp_lib_format) && defined(__STDCPP_FLOAT16_T__)
    using Share = Validated<std::float16_t, Finite, Between<0, 1>>;
    CHECK(Share::violation(2.5f16) == "value 2.5: expected >= 0 and <= 1" && Share::try_from(0.5f16));
    CHECK((Validated<std::vector<std::float16_t>, Each<AtMost<0.5f16>>>::violation({1.5f16}) == "element 0: value 1.5: expected <= 0.5"));
#endif
}

// A std::function that is made from a validated one is a copy of the function in it, and
// does not hold the Validated. So a Validated has no operator().
int twice(int n) { return 2 * n; }

void test_function() {
    using Function = std::function<int(int)>;
    using Callback = Validated<Function, NotNull>;
    static_assert(!std::is_invocable_v<Callback, int>);
    Callback callback{twice};
    CHECK(callback.get()(2) == 4 && !Callback::try_from(nullptr) && !Callback::try_from(Function{}));
    Function first{callback}, second = callback, third;
    third = callback;
    const std::vector<Function> list{callback, first, second, third};
    CHECK(std::ranges::all_of(list, [](const Function& f) { return f.target<int (*)(int)>() != nullptr && f(2) == 4; }));
}

void test_not_blank() {
    CHECK(Validated<std::string, NotBlank>::violation("  ") == "value \"  \": expected not blank");
}

// ---------------------------------------------------------------------------
// 13. Conversions between types with a related T
// ---------------------------------------------------------------------------

using NameText = Validated<std::string, NonEmpty, SizeAtMost<40>>;
using NameView = Validated<std::string_view, NonEmpty, SizeAtMost<40>>;
using AnyView = Validated<std::string_view, NonEmpty>;
template <typename From, typename To>
constexpr bool converts = std::is_convertible_v<From, To>;

// A std::string_view of a std::string, if the rules allow it. Not back, because that copies.
static_assert(converts<NameText, NameView> && converts<const NameText&, AnyView> && !converts<NameView, NameText>);
static_assert(!converts<Validated<std::string, NonEmpty>, NameView>);   // SizeAtMost<40> is not proven
static_assert(std::is_constructible_v<NameView, Validated<std::string, NonEmpty>>);
static_assert(!converts<NameText::With<Secret>, NameView> && converts<NameText::With<Secret>, NameView::With<Secret>>);
static_assert(!converts<std::string, NameView> && !converts<std::string_view, NameView>);

// The same for the other strings. No string converts to the view of another one.
static_assert(converts<Validated<std::wstring, NonEmpty>, std::wstring_view> && converts<Validated<std::u16string, NonEmpty>, Validated<std::u16string_view, NonEmpty>>);
static_assert(!converts<Validated<std::wstring>, std::string_view> && !converts<Validated<std::string>, std::wstring_view> && !converts<Validated<std::wstring>, std::u16string_view>);
static_assert(!converts<Validated<std::wstring, Secret, NonEmpty>, Validated<std::wstring_view, NonEmpty>> && !converts<Validated<std::wstring>, Validated<std::wstring_view, NonEmpty>>);

struct Animal { int legs = 4; };
struct Collar { int id = 0; };
struct Dog : Collar, Animal {};   // the Animal in a Dog has another address
template <typename Pointer, typename... More>
using Owned = Validated<Pointer, NotNull, More...>;

static_assert(converts<Owned<Dog*>, Owned<const Dog*>> && !converts<Owned<const Dog*>, Owned<Dog*>>);
static_assert(converts<Owned<Dog*>, Owned<const Animal*>> && !converts<Owned<Animal*>, Owned<Dog*>>);
static_assert(converts<Owned<std::shared_ptr<Dog>>, Owned<std::shared_ptr<const Animal>>>);
static_assert(converts<Owned<std::unique_ptr<Dog>>, Owned<std::unique_ptr<const Dog>>>);
static_assert(!converts<const Owned<std::unique_ptr<Dog>>&, Owned<std::unique_ptr<const Dog>>>);   // needs a move
static_assert(!converts<Validated<Dog*, Tag<"x">>, Owned<const Dog*>>);    // NotNull is not proven
static_assert(converts<Owned<Dog*, Tag<"pet">>, Owned<const Dog*, Tag<"pet">>> && !converts<Owned<Dog*>, Owned<const Dog*, Tag<"pet">>>);

// Any other rule can give another answer for the pointer after the conversion.
struct IsDog {
    static constexpr bool passes(const auto* p) { return std::same_as<std::remove_cvref_t<decltype(*p)>, Dog>; }
    static std::string requirement() { return "a dog"; }
};
struct HasFourLegs {
    static bool passes(const auto& p) { return p->legs == 4; }
    static std::string requirement() { return "with four legs"; }
};
static_assert(converts<Owned<Dog*, IsDog>, Owned<const Animal*>> && !converts<Owned<Dog*, IsDog>, Owned<const Animal*, IsDog>>);

// It needs an explicit conversion, which runs the rules.
template <typename V, typename From>
constexpr bool takes_other = std::is_constructible_v<V, From> && requires(const From& from) { V::try_from(from); V::violation(from); V::violations(from); };
using SharedDog = Owned<std::shared_ptr<Dog>, HasFourLegs>;
using SharedConstDog = Owned<std::shared_ptr<const Dog>, HasFourLegs>;
static_assert(takes_other<SharedConstDog, SharedDog> && !converts<SharedDog, SharedConstDog> && takes_other<Owned<std::shared_ptr<Animal>>, Owned<std::shared_ptr<Dog>>>);
static_assert(!takes_other<Owned<std::shared_ptr<Dog>>, Owned<std::shared_ptr<const Dog>>> && !takes_other<Owned<std::shared_ptr<Dog>>, Owned<std::shared_ptr<Animal>>>);
static_assert(!takes_other<Validated<bool>, Owned<std::shared_ptr<Dog>>> && !takes_other<Validated<std::string>, Owned<const char*>>);   // it can be null

// Numbers do not convert by themselves, also if every value fits.
static_assert(!converts<Validated<int, Positive>, Validated<int16_t, Positive>> && !converts<Validated<int16_t, Positive>, Validated<int, Positive>>);

std::size_t view_size(NameView name) { return name.size(); }
template <typename View>
std::size_t size_of_view(View view) { return view.size(); }
int legs(Owned<const Animal*> animal) { return animal->legs; }

template <typename String>
void test_string() {
    using C     = typename String::value_type;
    using View  = std::basic_string_view<C>;
    using Text  = Validated<String, NonEmpty, SizeAtMost<4>>;
    using AView = Validated<View, NonEmpty>;
    const String ann{C('a'), C('n'), C('n')};
    const View   view = ann;
    const Text   name{view};   // copies the text
    CHECK(name == ann && name == view && Text::try_from(view) == name && !Text::try_from(View()) && Text::violation(View()) && Text::violations(View()).size() == 1);
    CHECK(size_of_view<View>(name) == 3 && size_of_view<AView>(name) == 3 && AView{name}.data() == name.data());   // no copy
    using Letters = Validated<View, NonEmpty, Unique>;
    CHECK(!Letters::try_from(name) && Letters::try_from(Text{String(1, C('a'))}));
    CHECK((name + ann).size() == 6 && (ann + name).size() == 6 && (name + name).size() == 6 && (name + C('s')).size() == 4);
#if defined(__cpp_lib_expected)
    CHECK(Text::check(view) == name && !Text::check(View()));
#endif
}

void test_related() {
    test_string<std::string>();
    test_string<std::wstring>();
    test_string<std::u16string>();
    test_string<std::u32string>();
#if defined(__cpp_char8_t)
    test_string<std::u8string>();
#endif
    const Owned<std::shared_ptr<Dog>> rex{std::make_shared<Dog>()};
    CHECK(SharedConstDog::try_from(rex)->get() == rex.get() && SharedConstDog{rex}->legs == 4);
    rex->legs = 3;
    CHECK(!SharedConstDog::try_from(rex) && SharedConstDog::violation(rex) == "value: expected with four legs");
    const NameText ann{"ann"};
    CHECK(view_size(ann) == 3 && NameView{ann}.data() == ann.data());   // no copy
    CHECK(NameView::try_from(Validated<std::string, NonEmpty>{std::string(41, 'x')}) == std::nullopt);

    Dog dog;
    dog.legs = 3;
    CHECK(legs(Owned<Dog*>{&dog}) == 3 && Owned<const Animal*>{Owned<Dog*>{&dog}} == static_cast<Animal*>(&dog));
    const Owned<std::shared_ptr<Dog>> shared{std::make_shared<Dog>()};
    const Owned<std::shared_ptr<const Animal>> animal = shared;
    CHECK(shared.get().use_count() == 2 && animal->legs == 4);
    Owned<std::unique_ptr<Dog>> unique{std::make_unique<Dog>()};
    const Owned<std::unique_ptr<const Dog>> fixed = std::move(unique);
    CHECK(fixed->legs == 4 && unique.get() == nullptr);

    // A validated string compares with a validated std::string_view.
    const NameView same{"ann"}, later{"bob"};
    CHECK(ann == same && same == ann && ann != later && ann < later && later > ann && (ann <=> same) == 0);
    std::vector<NameText> names{NameText{"bob"}, ann};
    CHECK(std::ranges::find(names, same) == names.begin() + 1);
}

// ---------------------------------------------------------------------------
// 14. Satisfies with a member of a class
// ---------------------------------------------------------------------------

struct Paper {
    bool signed_ = false;
    int  pages   = 1;
    constexpr bool is_signed() const { return signed_; }
    constexpr bool is_short() const noexcept { return pages < 10; }
    constexpr int  odd_pages() const { return pages % 2; }
    bool sign() { return signed_ = true; }
    constexpr bool has(int n) const { return pages == n; }
    std::string title() const { return "title"; }
};
struct Contract : Paper {};

using Signed       = Satisfies<&Paper::is_signed, "a signed paper">;
using SignedPaper  = Validated<Paper, Signed, Satisfies<&Paper::is_short, "a short paper">>;
using SignedMember = Satisfies<&Paper::signed_, "a signed paper">;

static_assert(SignedPaper::try_from(Paper{true, 3}) && !SignedPaper::try_from(Paper{false, 3}) && !SignedPaper::try_from(Paper{true, 30}));
static_assert(SignedPaper{Paper{true, 3}}->pages == 3);
static_assert(RuleFor<SignedMember, Paper> && RuleFor<Signed, Contract> && RuleFor<Satisfies<&Paper::odd_pages, "x">, Paper>);
static_assert(RuleFor<Signed, const Paper*> && RuleFor<Signed, std::unique_ptr<Contract>> && RuleFor<SignedMember, std::shared_ptr<Paper>>);
// These are errors at the `using` line.
static_assert(!RuleFor<Signed, int> && !RuleFor<Signed, int*> && !RuleFor<SignedMember, std::string>);
static_assert(!RuleFor<Satisfies<&Paper::sign, "x">, Paper> && !RuleFor<Satisfies<&Paper::sign, "x">, const Paper*>);   // not const
static_assert(!RuleFor<Satisfies<&Paper::has, "x">, Paper> && !RuleFor<Satisfies<&Paper::title, "x">, Paper>);

// A class that inherits the member, and has its definition after the `using` line.
struct Letterhead;
template <typename T>
using SignedLater = Validated<T, Signed, SignedMember>;
using LaterPointer = Validated<const Letterhead*, NotNull, Signed, SignedMember>;
using LaterOwner   = Validated<std::shared_ptr<Letterhead>, NotNull, Signed>;
using LaterList    = Validated<std::vector<Letterhead>, Each<Signed>>;
using Later        = SignedLater<Letterhead>;
struct Letterhead : Paper {
    std::vector<Validated<const Letterhead*, NotNull, Signed>> copies = {};
    std::vector<SignedLater<Letterhead>> pages_of = {};
};

struct Parcel { double weight = 0; float height() const { return 0.5f; } };
struct Port {   // a register of a device
    unsigned ready = 1;
    bool is_ready() const volatile { return ready != 0; }
};

void test_member() {
    const Letterhead head{{true}};
    CHECK(Later::try_from(head) && !Later::try_from(Letterhead{}) && LaterPointer::try_from(&head) && LaterPointer::violations(nullptr).size() == 1);
    CHECK(LaterOwner::try_from(std::make_shared<Letterhead>(head)) && LaterList::violation({head, Letterhead{}}) == "element 1: value: expected a signed paper");
    CHECK(!Validated<Parcel, Satisfies<&Parcel::weight, "a weight">>::try_from(Parcel{}) && Validated<Parcel, Satisfies<&Parcel::height, "a height">>::try_from(Parcel{}));
    CHECK(SignedPaper::violation(Paper{}) == "value: expected a signed paper");
    CHECK(SignedPaper::violations(Paper{false, 20}).size() == 2);
    CHECK(Validated<Contract, SignedMember>::try_from(Contract{{true}}) && !Validated<Contract, SignedMember>::try_from(Contract{}));
    const Paper paper{true};
    const Paper blank;
    volatile Port port;
    using Device = Validated<volatile Port*, NotNull, Satisfies<&Port::ready, "a ready port">, Satisfies<&Port::is_ready, "a ready port">>;
    CHECK(Device::try_from(&port) && !Device::try_from(nullptr));
    port.ready = 0;
    CHECK(Device::violations(&port).size() == 2);
    CHECK(!Satisfies<&Port::ready, "a ready port">::passes(port) && !Satisfies<&Port::is_ready, "a ready port">::passes(port));
    using Pointer = Validated<const Paper*, NotNull, Signed, SignedMember>;
    CHECK(Pointer::try_from(&paper) && Pointer::violations(&blank).size() == 2 && Pointer::violations(nullptr).size() == 1);
    using Owner = Validated<std::unique_ptr<Contract>, NotNull, Not<Signed>, Not<SignedMember>>;
    CHECK(Owner::try_from(std::make_unique<Contract>()) && !Owner::try_from(std::make_unique<Contract>(Contract{{true}})));
    using Papers = Validated<std::vector<Paper>, Each<AnyOf<Signed, SignedMember>>>;
    CHECK(Papers::try_from({paper}) && Papers::violation({paper, blank}) == "element 1: value: expected a signed paper, or a signed paper");
    using Brief = Validated<Paper, Satisfies<&Paper::is_short, "a short paper">>;
    using Briefs = Validated<std::vector<Brief>, Each<Signed>, Each<SignedMember>>;
    Validated<std::reference_wrapper<const Paper>, Signed, SignedMember> reference{std::cref(paper)};
    CHECK(&reference.get().get() == &paper && !decltype(reference)::try_from(std::cref(blank)));
    Paper draft;   // through a pointer, a member that is not const can be a rule
    CHECK(Validated<Paper*, NotNull, Satisfies<&Paper::sign, "a paper to sign">>::try_from(&draft) && draft.signed_);
    CHECK(Briefs::try_from({Brief{paper}}) && !Briefs::try_from({Brief{blank}}));
}

// ---------------------------------------------------------------------------
// 15. The number of characters in a text
// ---------------------------------------------------------------------------

inline constexpr int two = 2;
inline std::atomic<std::size_t> longest{4};

static_assert(SizeIs<6>::passes(std::string_view("\u65e5\u672c")) && CharactersIs<2>::passes("\u65e5\u672c") && !CharactersIs<6>::passes("\u65e5\u672c"));
static_assert(CharactersIs<0>::passes("") && CharactersAtLeast<0>::passes("") && !CharactersAtLeast<1>::passes(""));
static_assert(CharactersIs<4>::passes("a\u00e9\u20ac\U0001F600"));   // 1, 2, 3 and 4 bytes
static_assert(CharactersAtMost<2>::passes("\u00e9\u00e9") && !CharactersAtMost<2>::passes("abc"));
static_assert(CharactersBetween<2, 3>::passes("\u00e9\u00e9") && !CharactersBetween<2, 3>::passes("\u00e9") && !CharactersBetween<2, 3>::passes("abcd"));
// Each byte that is not well-formed counts, so such text cannot get under a limit.
static_assert(CharactersIs<4>::passes("\x80\x80\x80\x80") && CharactersIs<2>::passes("\xC3" "a") && CharactersIs<1>::passes("\xC3"));
static_assert(CharactersIs<2>::passes("\xE2\x82") && CharactersIs<3>::passes("\xED\xA0\x80") && CharactersIs<4>::passes("\xFF\xFE\xF8\xC0"));
static_assert(CharactersIsVar<two>::passes("\u00e9\u00e9") && !CharactersIsVar<two>::passes("\u00e9"));
static_assert(CharactersAtLeastVar<two>::passes("\u00e9\u00e9") && !CharactersAtLeastVar<two>::passes("\u00e9"));
static_assert(CharactersAtMostVar<two>::passes("\u00e9\u00e9") && !CharactersAtMostVar<two>::passes("abc"));
static_assert(CharactersIs<5>::count == 5 && CharactersAtLeast<5>::min == 5 && CharactersAtMost<5>::max == 5);
static_assert(!RuleFor<CharactersAtMost<5>, std::vector<int>> && !RuleFor<CharactersAtMost<5>, int>);

void test_characters() {
    using City = Validated<std::string, CharactersBetween<1, 6>>;
    CHECK(City::try_from("Z\u00fcrich") && City::try_from("\u6771\u4eac") && !City::try_from("") && !City::try_from("Gen\u00e8ves"));
    CHECK(City::violation("") == "value \"\": expected >= 1 character and <= 6 characters");
    CHECK(Validated<std::string, CharactersIs<2>>::violation("abc") == "value \"abc\": expected 2 characters");
    using Tweet = Validated<std::string_view, CharactersAtMostVar<longest>>;
    CHECK(Tweet::try_from("\u6771\u4eac\u6771\u4eac") && Tweet::violation("abcde") == "value \"abcde\": expected <= 4 characters");
    longest = 1;
    CHECK(Tweet::violation("abcde") == "value \"abcde\": expected <= 1 character" && Tweet::try_from("\u6771"));
    CHECK((CharactersBetweenVar<two, longest>::requirement() == ">= 2 characters and <= 1 character"));
    CHECK(Validated<const char*, NotNull, CharactersAtLeast<3>>::try_from("ann"));
}

// ---------------------------------------------------------------------------
// 16. Sorted and Unique say which element, and Unique is fast for a sorted list
// ---------------------------------------------------------------------------

struct Letter {   // == and < do not agree: 'a' == 'A', and 'A' < 'a'
    char c;
    friend constexpr bool operator==(Letter a, Letter b) { return (a.c | 0x20) == (b.c | 0x20); }
    friend constexpr bool operator<(Letter a, Letter b) { return a.c < b.c; }
};
static_assert(Letter{'A'} < Letter{'a'} && Letter{'A'} == Letter{'a'});

// A rule that inherits from one of them keeps its own message.
struct Ascending : Sorted { static std::string requirement() { return "in ascending order"; } };
struct Different : Unique { static std::string requirement() { return "all different"; } };

// This works in a range-for, but the iterator has no == and no assignment. Only Sorted needs
// an it++.
template <bool Postfix = false>
struct Triple {
    struct Iterator {
        const int* at;
        explicit Iterator(const int* p) : at(p) {}
        Iterator(const Iterator&) = default;
        Iterator& operator=(const Iterator&) = delete;
        const int& operator*() const { return *at; }
        bool operator!=(const Iterator& other) const { return at != other.at; }
        Iterator& operator++() { ++at; return *this; }
        Iterator operator++(int) requires Postfix { Iterator old = *this; ++at; return old; }
    };
    int numbers[3];
    Iterator begin() const { return Iterator(numbers); }
    Iterator end() const { return Iterator(numbers + 3); }
};


// The same, and the end has another type. It does not compare with itself.
template <bool Postfix = false>
struct Countdown {
    struct Iterator {
        int now;
        int operator*() const { return now % 4; }
        bool operator==(std::default_sentinel_t) const { return now == 0; }
        Iterator& operator++() { --now; return *this; }
        Iterator operator++(int) requires Postfix { Iterator old = *this; --now; return old; }
    };
    int from;
    Iterator begin() const { return {from}; }
    std::default_sentinel_t end() const { return {}; }
};

void test_order() {
    CHECK(Validated<std::vector<int>, Ascending>::violation({2, 1}) == "value: expected in ascending order");
    CHECK(Validated<std::vector<int>, Different>::violation({2, 2}) == "value: expected all different");
    CHECK(Validated<Triple<>, Unique>::violation(Triple<>{{1, 2, 1}}) == "element 2: value 1: expected without duplicates" && Unique::passes(Triple<>{{1, 2, 3}}));
    CHECK(Validated<Triple<true>, Sorted>::violation(Triple<true>{{1, 2, 1}}) == "element 2: value 1: expected sorted" && Sorted::passes(Triple<true>{{1, 2, 2}}));
    CHECK(Validated<Countdown<>, Unique>::violation(Countdown<>{6}) == "element 4: value 2: expected without duplicates" && Unique::passes(Countdown<>{4}));   // 2 1 0 3 2 1
    CHECK(Validated<Countdown<true>, Sorted>::violation(Countdown<true>{6}) == "element 1: value 1: expected sorted" && Sorted::passes(Countdown<true>{0}) && Sorted::passes(Countdown<true>{1}));
    using Numbers = std::vector<int>;
    using Rising  = Validated<Numbers, Sorted, Unique>;
    CHECK(Rising::violation({5, 7, 7, 6, 1}) == "element 3: value 6: expected sorted");
    CHECK(Rising::violation({5, 7, 7, 8}) == "element 2: value 7: expected without duplicates");
    CHECK((Rising::violations({4, 9, 4, 9}) == std::vector<std::string>{"element 2: value 4: expected sorted", "element 2: value 4: expected without duplicates"}));
    CHECK(Rising::try_from({}) && Rising::try_from({1}) && Rising::try_from({1, 2, 3}));
    CHECK(Validated<Numbers, Unique>::violation({3, 1, 2, 5, 1}) == "element 4: value 1: expected without duplicates");
    CHECK(Validated<std::vector<std::string>, Unique>::violation({"b", "a", "b"}) == "element 2: value \"b\": expected without duplicates");
    CHECK(Validated<std::vector<Point>, Unique>::violation({{1, 2}, {1, 2}}) == "element 1: value: expected without duplicates");
    CHECK(Validated<std::vector<bool>, Unique>::violation({true, false, true}) == "element 2: value true: expected without duplicates");
    CHECK(Validated<Numbers, Secret, Sorted>::violation({2, 1}) == "element 1: value: expected sorted");
    using Codes = std::vector<Validated<int, Secret>>;
    CHECK(Validated<Codes, Unique>::violation(Codes{Validated<int, Secret>{7}, Validated<int, Secret>{7}}) == "element 1: value: expected without duplicates");
    CHECK(Validated<Numbers, Named<Sorted, "in order">>::violation({2, 1}) == "value: expected in order");
    CHECK(Validated<Numbers, Not<Unique>>::violation({2, 1}) == "value: expected not without duplicates");

    // A stream gives each element only once.
    using Once = std::ranges::subrange<std::istream_iterator<int>>;
    const auto sorted_stream = [](const char* text) {
        std::istringstream stream(text);
        return Sorted::passes(Once(std::istream_iterator<int>(stream), std::istream_iterator<int>()));
    };
    CHECK(sorted_stream("1 2 3 4 5 6") && sorted_stream("") && sorted_stream("5") && !sorted_stream("1 9 2") && !sorted_stream("2 1"));
    std::istringstream stream("5 1 4");   // for the message, there is no element 1 any more
    CHECK(Validated<Once, Sorted>::violation(Once(std::istream_iterator<int>(stream), std::istream_iterator<int>())) == "value: expected sorted");

    // NaN has no order, and equals nothing.
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!Unique::passes(std::array{1.0, nan, 1.0}) && !Unique::passes(std::array{nan, 1.0, 1.0}) && !Unique::passes(std::array{2.0, nan, 3.0, 2.0}));
    CHECK(Unique::passes(std::array{nan, nan}) && Unique::passes(std::array{1.0, nan, 2.0, nan}) && !Unique::passes(std::array{-0.0, 0.0}));
    static constexpr int one = 1, other = 1;
    CHECK(Unique::passes(std::array{&one, &other}) && !Unique::passes(std::array{&one, &one}));
    // GCC 11, and GCC with a sanitizer, do not compare all of these at compile time.
#if !defined(__GNUC__) || defined(__clang__) || (__GNUC__ > 11 && !defined(__SANITIZE_ADDRESS__))
    static_assert(!Unique::passes(std::array{1.0, nan, 1.0}) && !Unique::passes(std::array{nan, 1.0, 1.0}) && !Unique::passes(std::array{2.0, nan, 3.0, 2.0}));
    static_assert(Unique::passes(std::array{nan, nan}) && Unique::passes(std::array{1.0, nan, 2.0, nan}) && !Unique::passes(std::array{-0.0, 0.0}));
    static_assert(Unique::passes(std::array{&one, &other}) && !Unique::passes(std::array{&one, &one}));   // so there is no < here
#endif
    static_assert(!Unique::passes(std::array{Letter{'A'}, Letter{'a'}}) && Unique::passes(std::array{Letter{'A'}, Letter{'b'}}));

    // With a look at every pair, this takes minutes.
    Numbers many(2000000);
    for (std::size_t i = 0; i < many.size(); ++i) many[i] = static_cast<int>(i);
    CHECK(Rising::try_from(many));
    many.back() = 7;
    CHECK(Validated<Numbers, Unique>::violation(many) == "element 1999999: value 7: expected without duplicates");
}

// ---------------------------------------------------------------------------
// 17. InVar over a map: the value is one of its keys
// ---------------------------------------------------------------------------

std::map<std::string, int> prices{{"tea", 3}, {"coffee", 4}};
std::map<std::string, int, std::less<>> stock{{"tea", 30}};
std::unordered_map<int, std::string> cities{{7, "Bergen"}};
const std::map<int, bool> no_keys;
std::multimap<unsigned, int> ports{{4294967295u, 1}, {80, 2}};
std::map<double, int> rates{{0.5, 1}};
Validated<std::map<int, int>, NonEmpty> checked_keys{std::map<int, int>{{5, 6}}};
// Text, a number or a pair makes one of these, as with a JSON value. So it compares with a key and with an element.
struct Json {
    std::string text;
    Json(const std::string& s) : text(s) {}
    Json(int n) : text(std::to_string(n)) {}
    template <typename A, typename B>
    Json(const std::pair<A, B>& p) : text("[" + Json(p.first).text + "," + Json(p.second).text + "]") {}
    bool operator==(const Json&) const = default;
};
// Its == is an error for anything but the same type, and a test of it too.
struct StrictId {
    int n;
    template <typename T>
    constexpr auto operator==(const T& other) const { return n == other.n; }
    bool operator<(const StrictId& other) const { return n < other.n; }
};
std::map<StrictId, int> strict_keys{{StrictId{1}, 10}};
std::map<std::tuple<int, int>, int> board{{{1, 2}, 3}};
// The standard library of GCC 13 cannot compare a pair that has no const in it with an element.
void test_pair(const auto& entry, const auto& other) {
    if constexpr (requires { entry == *board.begin(); }) CHECK(InVar<board>::passes(entry) && !InVar<board>::passes(other));
}
int looks = 0;
struct CountingOrder { bool operator()(int a, int b) const { ++looks; return a < b; } };
std::map<int, int, CountingOrder> many_keys;

void test_map() {
    using Item = Validated<std::string, InVar<prices>>;
    CHECK(Item::try_from("tea") && !Item::try_from("milk") && !Item::try_from("3"));
    CHECK(Item::violation("milk") == "value \"milk\": expected one of {\"coffee\" \"tea\"}");
    CHECK(Validated<std::string_view, InVar<prices>>::try_from("tea") && Validated<std::string_view, InVar<stock>>::try_from("tea") && !InVar<stock>::passes("milk"));
    CHECK(Validated<int, InVar<cities>>::try_from(7) && Validated<int, InVar<cities>>::violation(8) == "value 8: expected one of {7}");
    CHECK(Validated<int, NotInVar<cities>>::try_from(8) && Validated<int, NotInVar<cities>>::violation(7) == "value 7: expected not one of {7}");
    CHECK(!InVar<no_keys>::passes(0) && InVar<no_keys>::requirement() == "one of {}" && InVar<checked_keys>::passes(5) && !InVar<checked_keys>::passes(6));
    CHECK(!InVar<ports>::passes(-1) && InVar<ports>::passes(80) && InVar<ports>::passes(4294967295ll) && InVar<rates>::passes(0.5f) && !InVar<rates>::passes(1.0));
    CHECK(InVar<prices>::passes(std::pair<const std::string, int>("tea", 3)) && !InVar<prices>::passes(std::pair<const std::string, int>("tea", 4)));
    using JsonItem = Validated<Json, InVar<prices>>;
    CHECK(JsonItem::try_from(Json("tea")) && !JsonItem::try_from(Json("milk")) && !JsonItem::try_from(Json(std::pair("tea", 3))));
    CHECK(JsonItem::violation(Json("milk")) == "value: expected one of {\"coffee\" \"tea\"}");
    CHECK(InVar<strict_keys>::passes(StrictId{1}) && !InVar<strict_keys>::passes(StrictId{2}) && InVar<strict_keys>::requirement() == "one of {(no text)}");
    CHECK(InVar<board>::passes(std::tuple(1, 2)) && !InVar<board>::passes(std::tuple(2, 1)));
    CHECK(InVar<board>::passes(decltype(board)::value_type{{1, 2}, 3}) && !InVar<board>::passes(decltype(board)::value_type{{1, 2}, 4}));
    test_pair(std::pair(std::tuple(1, 2), 3), std::pair(std::tuple(1, 2), 4));
    // It looks for the key, and does not read the whole map.
    for (int i = 0; i < 10000; ++i) many_keys[i] = i;
    looks = 0;
    CHECK(InVar<many_keys>::passes(9999) && !InVar<many_keys>::passes(10000) && looks < 100);
}
static_assert(!RuleFor<InVar<prices>, int> && !RuleFor<InVar<cities>, std::string> && RuleFor<InVar<prices>, std::string>);

// ---------------------------------------------------------------------------
// 18. Every problem of a number that arrives as text
// ---------------------------------------------------------------------------

using EvenQuantity = Validated<int16_t, Positive, Even, AtMost<1000>>;
using EvenColor    = Validated<uint32_t, AtMost<0xFFFFFFu>, Even>;
enum class Speed : uint8_t { low = 1, high = 2 };
using KnownSpeed = Validated<Speed, In<Speed::low, Speed::high>>;

std::string text_code(auto) { return "invalid"; }
std::string text_code(NotNull) { return "missing"; }
template <auto Max>
std::string text_code(AtMost<Max>) { return "too_large"; }
template <typename U>
std::string text_code(FitsIn<U>) { return "out_of_range"; }
template <typename T, int Base>
std::string text_code(ReadsAs<T, Base>) { return "not_a_number_in_base_" + std::to_string(Base); }

template <typename V, int Base = 10>
std::string text_codes(const auto& text) {
    std::string codes;
    V::template for_each_parse_violation<Base>(text, [&](auto rule) { codes += text_code(rule) + ' '; });
    return codes;
}

// An argument that is not text is an error. Clang 21 crashed here with more than one function for text.
template <typename V, typename Text>
concept ReadsEvery = requires(const Text& text) { V::parse_violations(text); } ||
                     requires(const Text& text) { V::for_each_parse_violation(text, [](auto) {}); } ||
                     requires(const Text& text) { V::template for_each_parse_violation<16>(text, [](auto) {}); };
static_assert(!ReadsEvery<EvenQuantity, int> && !ReadsEvery<EvenQuantity, std::optional<std::string>> && !ReadsEvery<EvenQuantity, EvenQuantity>);
static_assert(ReadsEvery<EvenQuantity, char[3]> && ReadsEvery<EvenQuantity, std::nullptr_t> && !ReadsEvery<Name, char[3]>);

// The new functions agree with the ones for the first problem, and with those for a number.
template <typename V, int Base = 10>
void test_every_problem(const auto& text) {
    using Number = Validated<typename V::value_type>;
    const std::vector<std::string> reasons = V::template parse_violations<Base>(text);
    CHECK(reasons.empty() == V::template parse<Base>(text).has_value() && reasons.empty() == text_codes<V, Base>(text).empty());
    if (!reasons.empty()) CHECK(reasons.front() == V::template parse_violation<Base>(text));
    if (const auto number = Number::template parse<Base>(text)) CHECK(reasons == V::violations(number->get()));
    else CHECK(reasons.size() == 1);
}

void test_parse_every() {
    for (const char* text : {"5001", "-5", "8", "abc", "70000", "-70000", "", " 8", "0x1F", static_cast<const char*>(nullptr)}) {
        test_every_problem<EvenQuantity>(text);
        test_every_problem<EvenColor, 16>(text);
        test_every_problem<KnownSpeed>(text);
        test_every_problem<EvenQuantity::With<Secret>>(text);
    }
    CHECK((EvenQuantity::parse_violations("5001") == Messages{"value 5001: expected even", "value 5001: expected <= 1000"}));
    CHECK((EvenQuantity::parse_violations(std::string("abc")) == Messages{"value \"abc\": expected a whole number"}));
    CHECK((EvenQuantity::parse_violations(std::string_view("70000")) == Messages{"value \"70000\": expected representable in a signed 16-bit integer"}));
    CHECK((EvenQuantity::parse_violations(Validated<std::string, Secret>{"5001"}) == Messages{"value: expected even", "value: expected <= 1000"}));
    CHECK((EvenQuantity::parse_violations(Validated<std::string, Secret>{"abc"}) == Messages{"value: expected a whole number"}));
    CHECK((EvenColor::parse_violations<16>("1000001") == Messages{"value 16777217: expected <= 16777215", "value 16777217: expected even"}));

    CHECK(text_codes<EvenQuantity>("5001") == "invalid too_large " && text_codes<EvenQuantity>("abc") == "not_a_number_in_base_10 ");
    CHECK(text_codes<EvenQuantity>("70000") == "out_of_range " && text_codes<EvenQuantity>(static_cast<const char*>(nullptr)) == "missing ");
    CHECK((text_codes<EvenColor, 16>("xyz") == "not_a_number_in_base_16 ") && (text_codes<EvenColor, 16>("fffffffff") == "out_of_range "));
    CHECK(text_codes<KnownSpeed>("7") == "invalid " && text_codes<KnownSpeed>("300") == "out_of_range " && text_codes<KnownSpeed>("2").empty());
    std::string rule_text;   // a visitor can return something. for_each_parse_violation ignores it.
    EvenQuantity::for_each_parse_violation("x", [&](auto rule) { return rule_text = rule.requirement(); });
    CHECK(rule_text == "a whole number, representable in a signed 16-bit integer");

    // The rule for text that stays text
    using ThreadCount = Validated<std::string, AnyOf<InText<"auto">, ReadsAs<int16_t>>>;
    CHECK(ThreadCount::try_from("auto") && ThreadCount::try_from("-8") && !ThreadCount::try_from("8 ") && !ThreadCount::try_from("70000") && !ThreadCount::try_from(""));
    CHECK((Validated<std::string, ReadsAs<uint32_t, 16>>::violation("0xFF") == "value \"0xFF\": expected a whole number >= 0 in base 16, representable in an unsigned 32-bit integer"));
#if __cplusplus > 202002L && defined(__cpp_lib_constexpr_charconv)
    static_assert(EvenQuantity::parse_violations("8").empty() && ReadsAs<int>::passes("5") && !ReadsAs<int>::passes("five"));
#endif
#if !defined(_LIBCPP_VERSION) || _LIBCPP_VERSION >= 200000   // older ones cannot read a double
    using Share = Validated<double, Finite, AtMost<1.0>>;
    CHECK(text_codes<Share>("2.5") == "too_large " && text_codes<Share>("1e999") == "not_a_number_in_base_10 " && text_codes<Share>("x") == "not_a_number_in_base_10 ");
    CHECK(Share::parse_violations("1e999").front() == "value \"1e999\": expected a number that its type can hold");
    CHECK(ReadsAs<double>::passes("2.5e3") && !ReadsAs<double>::passes("1e999") && ReadsAs<double>::requirement() == "a number that its type can hold");
#endif
}

// ---------------------------------------------------------------------------
// 19. The text rules take a std::u8string
// ---------------------------------------------------------------------------

#if defined(__cpp_char8_t)
inline std::string    accent = "\u00e9";
inline std::u8string  accent8 = u8"\u00e9";
inline constexpr char8_t site8[] = u8"https://";
inline std::set<std::u8string> cities8{u8"Oslo", u8"Z\u00fcrich"};

// At compile time too. A rule can have a u8 literal.
static_assert(CharactersIs<2>::passes(u8"\u65e5\u672c") && !CharactersIs<6>::passes(u8"\u65e5\u672c") && CharactersIs<0>::passes(u8""));
static_assert(Hostname::passes(u8"example.org") && !Hostname::passes(u8"-x") && Uuid::passes(std::u8string_view(u8"123e4567-e89b-12d3-a456-426614174000")));
static_assert(OnlyChars<u8"a\u00e9">::passes("\u00e9a") && OnlyChars<"a\u00e9">::passes(u8"\u00e9a") && !OnlyChars<u8"a\u00e9">::passes(u8"\u00e8"));
static_assert(StartsWithVar<site8>::passes("https://a") && !StartsWithVar<site8>::passes(u8"http://a"));
static_assert(InText<u8"\u00e9", "e">::passes("\u00e9") && Not<Contains<u8"\u00e9">>::passes(u8"e") && AllOf<NotBlank, Utf8>::passes(u8" x"));
constexpr Validated<std::u8string_view, Utf8, CharactersAtMost<2>> tokyo8{u8"\u6771\u4eac"};
static_assert(tokyo8.size() == 6 && !decltype(tokyo8)::try_from(u8"\u6771\u4eac\u6771"));
static_assert(RuleFor<StartsWith<"a">, std::u8string> && RuleFor<StartsWith<"a">, const char8_t*> && RuleFor<Utf8, const char8_t*>);
static_assert(!RuleFor<StartsWith<"a">, std::u16string> && !RuleFor<StartsWith<"a">, std::vector<char8_t>> && !RuleFor<StartsWith<"a">, char8_t>);

inline constexpr const char8_t* units8[] = {u8"\u00b0C", u8"\u00b0F"};
inline constexpr const char8_t* no_unit8[] = {nullptr};
inline Validated<const char8_t*, NotNull> site_pointer{u8"https://"};
inline std::atomic<const char8_t*> site_atomic{u8"https://"};
struct Name8 : Validated<std::u8string, NonEmpty> { using Validated::Validated; };
struct Password8 : Validated<std::u8string, Secret> { using Validated::Validated; };

// Says that it converts to anything, as a JSON value does. It is not text.
struct Anything {
    template <typename T>
        requires (!std::is_same_v<T, std::string_view>)
    operator T() const { return T::from_anything(); }
};
constexpr bool is_nothing(const Anything&) { return false; }

// `passes` takes everything that a std::string_view takes.
struct Changing { operator std::string_view() { return "abc"; } };   // not const
inline Changing changes;
static_assert(RuleFor<StartsWith<"ab">, Changing> && RuleFor<StartsWith<"ab">, char*> && !RuleFor<StartsWith<"ab">, std::wstring>);

// So also the braces of one, as in the rule of a program for its own packet.
struct Packet { const char* data; std::size_t size; };
struct TextPacket {
    static constexpr bool passes(const Packet& p) { return StartsWith<"ab">::passes({p.data, p.size}) && !NotBlank::passes({}); }
    static std::string requirement() { return "a text packet"; }
};
static_assert(TextPacket::passes({"abc", 2}) && !TextPacket::passes({"abc", 1}));

// A text rule in a Satisfies stops at the `using` line, as the rule itself does.
using IsHost = Satisfies<Hostname::passes, "a host">;
static_assert(RuleFor<IsHost, std::string> && RuleFor<IsHost, const char*> && RuleFor<IsHost, std::u8string> && RuleFor<IsHost, Changing>);
static_assert(!RuleFor<IsHost, int> && !RuleFor<IsHost, char> && !RuleFor<IsHost, std::wstring> && !RuleFor<IsHost, std::vector<int>>);

// Each rule gives the same answer for the same bytes.
template <typename... Rules>
void test_same_answer() {
    for (const std::string text : {"", " ", "a", "abc", "a\u00e9", "\u00e9\u00e9\u00e9", "\xC3", "\xFF\xFEz", "a\nb", "12", "-5", "ff", "https://a.b/c", "a.example.org", "10.0.0.1", "::1",
                                   "ann@example.org", "00:1A:2b:3C:4d:5E", "123e4567-e89b-12d3-a456-426614174000"}) {
        const std::u8string text8(text.begin(), text.end());
        CHECK(((Rules::passes(text) == Rules::passes(text8)) && ...) && ((Rules::passes(text) == Rules::passes(std::u8string_view(text8))) && ...));
        CHECK(((Rules::passes(text) == Rules::passes(text8.c_str())) && ...));
        CHECK(((Validated<std::string, Rules>::violation(text) == Validated<std::u8string, Rules>::violation(text8)) && ...));
        CHECK(((Validated<std::string, Rules>::try_from(text).has_value() == Validated<std::u8string, Rules>::try_from(text8).has_value()) && ...));
    }
}

void test_u8string() {
    test_same_answer<Printable, NotBlank, CharactersIs<3>, CharactersAtLeast<2>, CharactersAtMost<2>, CharactersBetween<1, 3>, StartsWith<"a">, EndsWith<"c">, Contains<"b">,
                     OnlyChars<"abc">, OnlyChars<"a\u00e9">, InText<"abc", "12">, NotInText<"abc">, ReadsAs<int>, ReadsAs<unsigned, 16>, Utf8>();
    test_same_answer<Hostname, Ipv4Address, Ipv6Address, IpAddress, EmailAddress, Url, MacAddress, Uuid, CharactersIsVar<two>, CharactersAtLeastVar<two>, CharactersAtMostVar<two>,
                     StartsWithVar<accent>, EndsWithVar<accent>, ContainsVar<accent>, OnlyCharsVar<accent>, StartsWithVar<accent8>, EndsWithVar<accent8>, ContainsVar<accent8>, OnlyCharsVar<accent8>>();
    CHECK(OnlyCharsVar<accent8>::requirement() == "only characters from \"\u00e9\"" && StartsWith<u8"\u00e9">::requirement() == "starting with \"\u00e9\"");
    Changing changing;
    char letters[] = "abc";
    const std::function<bool(std::string_view)> rule = StartsWith<"ab">::passes;
    CHECK(StartsWith<"ab">::passes(changing) && StartsWith<"ab">::passes(letters) && rule("abc") && !rule("bc"));
    const std::string site = "example.org";
    CHECK(Hostname::passes({site.data(), 7}) && !Hostname::passes({site.data(), 8}) && Hostname::passes({site.begin(), site.end()}) && !Hostname::passes({}));
    using City = Validated<std::u8string, Utf8, CharactersBetween<1, 6>>;
    CHECK(City::try_from(u8"Z\u00fcrich") && City::violation(u8"Gen\u00e8ves") == "value \"Gen\u00e8ves\": expected >= 1 character and <= 6 characters");
    CHECK(City::violation(u8"\x1B[2J....") == "value \"\\x1B[2J....\": expected >= 1 character and <= 6 characters");
    CHECK(Validated<Anything, Satisfies<is_nothing, "something">>::violation(Anything{}) == "value: expected something");
    CHECK(Validated<std::u8string, InVar<cities8>>::violation(u8"Rome") == "value \"Rome\": expected one of {\"Oslo\" \"Z\u00fcrich\"}");
    CHECK(Validated<std::u8string, Secret, NonEmpty, CharactersAtMost<2>>::violation(u8"abc") == "value: expected <= 2 characters");
    using Unit = Validated<std::u8string, InVar<units8>>;
    CHECK(Unit::violation(u8"K") == "value \"K\": expected one of {\"\u00b0C\" \"\u00b0F\"}" && InVar<no_unit8>::requirement() == "one of {null}");
    CHECK(StartsWithVar<site_pointer>::passes(u8"https://a") && !StartsWithVar<site_atomic>::passes("http://a") && StartsWithVar<site_atomic>::requirement() == "starting with \"https://\"");
    CHECK(StartsWithVar<changes>::passes("abcd") && EndsWithVar<changes>::requirement() == "ending with \"abc\"");
    CHECK(Hostname::passes(Name8{u8"a.b"}) && Validated<std::vector<Name8>, Each<Hostname>>::violation({Name8{u8"a b"}}) == "element 0: value \"a b\": expected a hostname");
    CHECK(Validated<Password8, Hostname>::violation(Password8{u8"a b"}) == "value: expected a hostname");
    using Cities = Validated<std::vector<City>, Each<CharactersAtMost<4>>, Unique>;
    CHECK(Cities::violation({City{u8"Oslo"}, City{u8"Bergen"}}) == "element 1: value \"Bergen\": expected <= 4 characters");
    CHECK((Validated<const char8_t*, NotNull, CharactersAtLeast<3>>::try_from(u8"ann")));
}
#else
void test_u8string() {}
#endif

// ---------------------------------------------------------------------------
// 20. Text that is gone after its conversion
// ---------------------------------------------------------------------------

// Converts to a view that owns its text. A message and a Var rule must read the text before it is gone.
struct OwnText : std::string_view {
    std::unique_ptr<const std::string> text;
    explicit OwnText(const std::string& s) : text(std::make_unique<const std::string>(s)) { static_cast<std::string_view&>(*this) = *text; }
};
struct MakesText {
    std::string s;
    operator OwnText() const { return OwnText(s); }
};
const MakesText made{"this-text-is-long-so-it-is-on-the-heap"};
bool is_empty(const MakesText& text) { return text.s.empty(); }

void test_short_text() {
    CHECK(StartsWithVar<made>::passes(made.s + "!") && EndsWithVar<made>::passes("!" + made.s) && ContainsVar<made>::passes(made.s) && OnlyCharsVar<made>::passes("this-heap"));
    CHECK(StartsWithVar<made>::requirement() == "starting with \"" + made.s + "\"");
    CHECK((Validated<MakesText, Satisfies<is_empty, "empty">>::violation(made) == "value \"" + made.s + "\": expected empty"));
}

// ---------------------------------------------------------------------------
// 21. A message shows the text of a std::wstring, a std::u16string and a std::u32string
// ---------------------------------------------------------------------------

struct Never {
    static constexpr bool passes(const auto&) { return false; }
    static std::string requirement() { return "x"; }
};
struct WideTitle : Validated<std::wstring, NonEmpty> { using Validated::Validated; };
struct WideKey : Validated<std::wstring, Secret, NonEmpty> { using Validated::Validated; };
struct Coupon : std::wstring {};
std::string describe_value(const Coupon&) { return "a coupon"; }

const std::set<std::wstring> modes{L"debug", L"info"};
constexpr std::wstring_view mode_views[] = {L"debug", L"\u00e9"};
constexpr wchar_t wide_line[] = L"abc";
constexpr const wchar_t* line_end = wide_line + 4;   // one after the last element
const std::vector<const wchar_t*> cursors{reinterpret_cast<const wchar_t*>(std::uintptr_t{32512}), line_end};
const std::map<std::u16string, int> wide_keys{{u"k", 1}};
const std::vector<Coupon> coupons(1);

template <typename T>
std::string shown(const T& v) { return *Validated<T, Never>::violation(v); }

void test_wide_text() {
    // The same text in each one: UTF-16 has two units for U+1F600, and a wchar_t is one or the other.
    const std::string euro = "value \"a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\": expected x";
    CHECK(shown(std::wstring(L"a\u00e9\u20ac\U0001F600")) == euro && shown(std::wstring_view(L"a\u00e9\u20ac\U0001F600")) == euro);
    CHECK(shown(std::u16string(u"a\u00e9\u20ac\U0001F600")) == euro && shown(std::u32string_view(U"a\u00e9\u20ac\U0001F600")) == euro);
    CHECK(shown(std::wstring()) == "value \"\": expected x" && shown(std::wstring(L"a\0b", 3)) == "value \"a\\x00b\": expected x");
    // Safe for a log, as other text
    CHECK(shown(std::wstring(L"a\nb\"\u202e")) == "value \"a\\nb\\\"\\xE2\\x80\\xAE\": expected x");

    // A unit that is not a character: half of a pair, and a number that is too large
    const std::string bad = "\xEF\xBF\xBD";
    CHECK(shown(std::u16string{u'a', char16_t{0xD83D}, u'b', char16_t{0xDE00}, char16_t{0xD83D}}) == "value \"a" + bad + "b" + bad + bad + "\": expected x");
    CHECK(shown(std::u32string{char32_t{0xD800}, char32_t{0x110000}, char32_t{0xFFFFFFFF}, U'z'}) == "value \"" + bad + bad + bad + "z\": expected x");

    // Long text is cut, and not inside a character
    const std::string a99(99, 'a');
    CHECK(shown(std::wstring(100, L'a')) == "value \"" + a99 + "a\": expected x" && shown(std::wstring(5000, L'a')) == "value \"" + a99 + "a\"... (size 5000): expected x");
    CHECK(shown(std::u16string(99, u'a') + u"\U0001F600z") == "value \"" + a99 + "\xF0\x9F\x98\x80\"... (size 102): expected x");

    // A list and a limit
    CHECK(Validated<std::wstring, InVar<modes>>::violation(L"warn") == "value \"warn\": expected one of {\"debug\" \"info\"}");
    CHECK(Validated<std::u16string, InVar<wide_keys>>::violation(u"q") == "value \"q\": expected one of {\"k\"}");
    CHECK(InVar<mode_views>::requirement() == "one of {\"debug\" \"\xC3\xA9\"}");
    CHECK((Validated<std::vector<std::wstring>, Each<InVar<modes>>>::violation({L"info", L"y"}) == "element 1: value \"y\": expected one of {\"debug\" \"info\"}"));
    // Not a pointer: these are not text
    CHECK(Validated<const wchar_t*, LessThanVar<line_end>>::violation(line_end) == "value: expected < (no text)");
    CHECK(Validated<const void*, InVar<cursors>>::violation(nullptr) == "value: expected one of {(no text) (no text)}");

    // A struct, a secret, and a class with a text of its own
    CHECK(shown(WideTitle{L"T"}) == "value \"T\": expected x" && shown(WideKey{L"T"}) == "value: expected x");
    CHECK((Validated<std::wstring, Secret, SizeAtMost<1>>::violation(L"pw") == "value: expected of size <= 1"));
    CHECK(shown(Coupon{}) == "a coupon: expected x" && InVar<coupons>::requirement() == "one of {a coupon}");
    CHECK(shown(std::vector<wchar_t>{L'a'}) == "value: expected x" && shown(L'a') == "value 97: expected x");
}

// ---------------------------------------------------------------------------
// 22. A message shows a std::filesystem::path
// ---------------------------------------------------------------------------

using Path = std::filesystem::path;
bool is_json(const Path& path) { return path.extension() == ".json"; }
using JsonFile = Validated<Path, Satisfies<is_json, "a .json file">>;
const std::set<Path> known_files{"app.conf", "app.d"};
const Path first_file = "b";

// A class with a few of the members of a path, and a text of its own.
struct Window {
    using string_type = std::string;
    string_type name = "main";
    const string_type& native() const { return name; }
    Window lexically_normal() const { return *this; }
};
std::string describe_value(const Window& window) { return "window " + window.name; }
const std::vector<Window> windows(1);

void test_path() {
    CHECK(JsonFile::violation("app.tmol") == "value \"app.tmol\": expected a .json file" && !JsonFile::violation("app.json"));
    CHECK(JsonFile::violation(Path("a\nb")) == "value \"a\\nb\": expected a .json file" && shown(Path()) == "value \"\": expected x");
    CHECK(JsonFile::violations("app.tmol") == std::vector<std::string>{"value \"app.tmol\": expected a .json file"});
    CHECK(Validated<Path, InVar<known_files>>::violation("a") == "value \"a\": expected one of {\"app.conf\" \"app.d\"}");
    CHECK(Validated<Path, AtLeastVar<first_file>>::violation("a") == "value \"a\": expected >= \"b\"");
    CHECK((Validated<std::vector<Path>, Each<Satisfies<is_json, "a .json file">>>::violation({"a.json", "b.txt"}) == "element 1: value \"b.txt\": expected a .json file"));
    CHECK((Validated<Path, Secret, Satisfies<is_json, "a .json file">>::violation("a") == "value: expected a .json file"));
    CHECK(shown(Window{}) == "window main: expected x" && InVar<windows>::requirement() == "one of {window main}");
    const Path e_acute(std::u16string(u"\u00e9"));
#if defined(_WIN32)
    CHECK(shown(Path("C:\\data")) == "value \"C:\\\\data\": expected x" && shown(e_acute) == "value \"\xC3\xA9\": expected x");
    CHECK(shown(Path(std::wstring{L'a', wchar_t{0xD800}})) == "value \"a\xEF\xBF\xBD\": expected x");   // does not throw
    CHECK(shown(Path(std::wstring(200, L'a'))) == "value \"" + std::string(100, 'a') + "\"... (size 200): expected x");
#else
    CHECK(shown(Path("/etc/app")) == "value \"/etc/app\": expected x" && shown(e_acute) == "value \"\xC3\xA9\": expected x");
    CHECK(shown(Path("a\xFF")) == "value \"a\\xFF\": expected x");   // a name can have any byte
    CHECK(shown(Path(std::string(200, 'a'))) == "value \"" + std::string(100, 'a') + "\"... (200 bytes): expected x");
#endif
}

// ---------------------------------------------------------------------------
// 23. The rules of a type as text
// ---------------------------------------------------------------------------

struct Loud {
    static constexpr bool passes(const auto&) { return true; }
    static const char* requirement() { return "loud"; }
};
struct Silent {
    static constexpr bool passes(const auto&) { return true; }
    static const char* requirement() { return ""; }
};
int most = 5;   // for a Var rule
using OneOrThree = AnyOf<In<1>, AtLeast<3>>;
using Small = Validated<int, Positive, AtMost<1000>>;
struct Derived : Small { using Validated::Validated; };

void test_requirement() {
    CHECK(Small::requirement() == "> 0 and <= 1000" && Derived::requirement() == "> 0 and <= 1000" && Validated<int>::requirement().empty());
    CHECK((Validated<int, Loud, Not<OneOrThree>, Named<Even, "a pair">>::requirement() == "loud and not (one of {1}, or >= 3) and a pair"));
    // No Secret and no Tag. An AnyOf has parentheses only next to another text.
    CHECK((Small::With<Tag<"width">>::requirement() == "> 0 and <= 1000" && Validated<int, Secret, Tag<"x">>::requirement().empty()));
    CHECK((Validated<std::string, Secret, SizeAtLeast<8>>::requirement() == "of size >= 8"));
    CHECK((Validated<int, OneOrThree, Tag<"x">>::requirement() == "one of {1}, or >= 3"));
    CHECK((Validated<int, OneOrThree, Even>::requirement() == "(one of {1}, or >= 3) and even"));
    CHECK((Validated<int, Silent, Positive, Silent, Even, Silent>::requirement() == "> 0 and even"));
    // Limits in the wrong order in two rules compile, as the type does
    CHECK((Validated<int, AtLeast<5>, AtMost<1>>::requirement() == ">= 5 and <= 1"));
    // A Var rule gives the value of now
    using Limited = Validated<int, AtMostVar<most>>;
    CHECK(Limited::requirement() == "<= 5");
    most = 7;
    CHECK(Limited::requirement() == "<= 7");
}

}  // namespace

int main() {
    test_text();
    test_pointers();
    test_text_list();
    test_standard_library();
    test_all_failures();
    test_element();
    test_parse();
    test_parse_reason();
    test_parse_base();
    test_container();
    test_join();
    test_which_rule();
    test_from_view();
    test_tag();
    test_own_text();
    test_time_limit();
    test_limit_with_no_number();
    test_not_blank();
    test_extended_float();
    test_function();
    test_related();
    test_member();
    test_characters();
    test_order();
    test_map();
    test_parse_every();
    test_u8string();
    test_short_text();
    test_wide_text();
    test_path();
    test_requirement();
    if (failures == 0) std::printf("feature tests passed (C++ %ld)\n", static_cast<long>(__cplusplus));
    return failures;
}
