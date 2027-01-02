// vetted.hpp - validated types for C++20, in a single header.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Paul Sorensen. The full license is at the end of this file.
//
// Check a value once, where it enters the program. The type carries the proof
// everywhere else. A vetted::Validated<T, Rules...> is a T that passes every
// Rule. The only way to make one is a constructor that runs the rules, so a
// function that accepts one never re-checks.
//
//     using Quantity = vetted::Validated<int16_t, vetted::Positive, vetted::AtMost<1000>>;
//
// Contents
//   1. Validated<T, Rules...>   the wrapper
//   2. The toolbox
//        rules about the value   Positive, AtMost<N>, In<...>, PowerOfTwo, FitsIn<U>, ...
//        rules from other rules  AllOf<...>, AnyOf<...>, Not<...>, Named<R, "text">, Between<Lo, Hi>, ...
//        rules that always pass  Secret (hides the value in messages), Tag<"name"> (a type of its own)
//        rules about containers  NonEmpty, SizeAtMost<N>, Each<R>, Sorted, Unique, ...
//        rules about text        StartsWith<"...">, CharactersAtMost<N>, ReadsAs<T>, Hostname, Url, Uuid, ...
//        rules against a variable AtMostVar<max>, InVar<allowed>, SizeAtMostVar<n>, ...
//        one-off rules           Satisfies<function, "text">, Satisfies<&Order::is_paid, "text">
//   3. Combining types          Both<A, B>, Common<A, B>, Either<A, B>
//
// Everything lives in namespace vetted. Requires C++20.
#pragma once

// The version of this header. CMakeLists.txt gives the same version in project(),
// and the inline namespace below has it too.
#define VETTED_VERSION_MAJOR 0
#define VETTED_VERSION_MINOR 8
#define VETTED_VERSION_PATCH 0

#if !defined(__cpp_concepts)
#error "vetted.hpp needs C++20: add -std=c++20, or /std:c++20 for MSVC"
#endif

#include <array>
#include <bit>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <iosfwd>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <version>

#if defined(__cpp_lib_expected)
#include <expected>
#endif
#if defined(__cpp_lib_format)
#include <format>
#endif

// Clang warns when a reference to a value inside a temporary outlives it. GCC 13
// and later do so without an attribute (-Wdangling-reference, in -Wextra).
#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::lifetimebound)
#define VETTED_LIFETIMEBOUND [[clang::lifetimebound]]
#endif
#endif
#if !defined(VETTED_LIFETIMEBOUND)
#define VETTED_LIFETIMEBOUND
#endif

// MSVC with /W4, and GCC and Clang with -Wshadow, warn about a local name in this file if you
// have a global one like it. GCC 13 and older do so for a global one after this file too.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4459)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif

namespace vetted {

// The version is in the name of every type, so two versions of this header can
// be in one program: yours, and one inside a library that you use. With the same
// names, the linker keeps one of the two rules for both. In your code the name
// is vetted::Validated.
inline namespace v0_8_0 {

// ============================================================================
// Validated<T, Rules...>
// ============================================================================
//
// A Validated<T, Rules...> is a T that passes every Rule. The only way to
// make one is a constructor that runs the rules. A function that receives
// one never re-checks its input.
//
// A Rule is any struct with two static functions (see the toolbox below):
//
//     static constexpr bool passes(T value);   // does the value pass?
//     static std::string   requirement();      // the condition. Or a const char*.
//
// Ways to make one:
//   - Validated{v}            throws std::invalid_argument on failure. Use it
//                             for values that must never be wrong (constants,
//                             config). In a constexpr context it fails the
//                             *build* instead.
//   - Validated::try_from(v)  returns std::nullopt on failure. Use it at the
//                             boundary, for untrusted input.
//   - Validated::check(v)     (C++23) returns std::expected<Validated,
//                             std::string>: the value, or the reason it failed.
//   - Validated::parse(text)  for a number as text. Like try_from. The others have
//                             one too: parse_check, parse_violation, and so on.
//
// Validated::violation(v) gives the reason without a value: the message of
// the first rule that fails, or std::nullopt. Use it in C++20, where there is
// no std::expected. Validated::violations(v) gives the message of every rule
// that fails. try_from, check and violation do not throw when a rule
// fails. (A failed allocation for the message can throw std::bad_alloc.) The
// result is the only sign of a failure, so they are all [[nodiscard]].
//
// A type can take more rules without a repeat of the rules it has, and two
// or more types with the same T can be combined (section 3):
//
//     using GiftQuantity = Quantity::With<AtMost<5>>;
//     using GiftPair     = Both<GiftQuantity, PairQuantity>;
//
// Between two Validated types with the same T (or a std::string and a
// std::string_view, or two related pointers), the rule lists decide the
// conversion. If every rule of the target is in the source, conversion is
// implicit and runs no check: a GiftQuantity is accepted wherever a Quantity is.
// If not, it is explicit (Validated{other} or try_from(other)) and runs only the
// rules the source did not already prove. It is explicit too if it loses the
// rule Secret.
//
// When T is an integer, a number of another type must be representable in T.
// Quantity::try_from(65537) is std::nullopt. It is not a Quantity of 1, which
// is what 65537 becomes when it is cut down to an int16_t. When T is an enum class,
// an integer must be representable in its underlying type.
//
// A moved-from Validated carries no proof. It holds whatever T leaves behind,
// so a moved-from Validated<std::string, NonEmpty> can be empty. Assign to it
// or destroy it, and do not read it. A trivially copyable T is not affected.

namespace detail {

// True for a type that the `using` line can test: a number, a pointer to one, text, and
// a std::vector or std::array of these. Any other type can need a class or an operator
// that comes later in the file, and a test of it that comes too early is an error. So
// there the first use of the rule is the test. This reads only the name of the type.
template <typename V>
constexpr bool known = std::is_arithmetic_v<V>;
template <typename V>
constexpr bool known<V*> = known<std::remove_cv_t<V>>;
template <typename C>
constexpr bool known<std::basic_string<C>> = known<C>;
template <typename C>
constexpr bool known<std::basic_string_view<C>> = known<C>;
template <typename E>
constexpr bool known<std::vector<E>> = known<E>;
template <typename E, std::size_t N>
constexpr bool known<std::array<E, N>> = known<E>;
template <typename... V>
concept unknown = !(known<std::remove_cvref_t<V>> && ...);

// The T of a Validated (see below). Any other type stays as it is.
template <typename V>
struct held {
    using type = V;
};

template <typename C>
constexpr bool is_character = false;
template <> inline constexpr bool is_character<char> = true;
template <> inline constexpr bool is_character<wchar_t> = true;
template <> inline constexpr bool is_character<char16_t> = true;
template <> inline constexpr bool is_character<char32_t> = true;
#if defined(__cpp_char8_t)
template <> inline constexpr bool is_character<char8_t> = true;
#endif

// False if C++ changes a V that goes to a function with a parameter P, such as a long, an
// unsigned or a double to an int. The function then checks another number than the one that
// Validated keeps. A character can change its sign, because the functions in <cctype> take
// an unsigned char, and those in <cwctype> a wint_t. An enum with no type after its name
// is not checked, because C++ does not say which numbers it has.
template <typename V, typename P>
constexpr bool keeps = true;
template <std::integral V, std::integral P>
constexpr bool keeps<V, P> =
    (std::numeric_limits<V>::digits <= std::numeric_limits<P>::digits && (std::is_unsigned_v<V> || std::is_signed_v<P>)) ||
    ((is_character<V> || (is_character<P> && sizeof(V) == 1)) && sizeof(V) <= sizeof(P) && !std::is_same_v<P, bool>);
template <std::integral V, std::floating_point P>
constexpr bool keeps<V, P> = std::numeric_limits<V>::digits <= std::numeric_limits<P>::digits;
template <std::floating_point V, std::integral P>
constexpr bool keeps<V, P> = false;
template <std::floating_point V, std::floating_point P>
constexpr bool keeps<V, P> = std::numeric_limits<V>::digits <= std::numeric_limits<P>::digits;
template <typename V, typename P>
    requires std::is_enum_v<V>
constexpr bool keeps<V, P> = keeps<std::underlying_type_t<V>, P> || !requires { V{0}; };

// For a function with one parameter: true if it takes a V, and gets the whole value.
// Call this and the functions like it with `detail::` in front. Without that, the compiler
// also looks for the name in the namespace of each class in the type of the argument, and
// for that it needs the definition of the class.
template <typename V, typename P>
concept goes_to = keeps<std::remove_cv_t<typename held<V>::type>, P> && (unknown<V, P> || std::is_convertible_v<V, P>);
template <typename V, typename R, typename P>
std::bool_constant<goes_to<V, std::remove_cvref_t<P>>> takes(R (*)(P));
template <typename V, typename F, typename R, typename P>
std::bool_constant<goes_to<V, std::remove_cvref_t<P>>> takes(R (F::*)(P) const);

// True if Rule::passes is one function that does not take the whole V. False for a
// template, such as passes(auto v), because its parameter has the type of the value.
// False for a passes with overloads too: decltype(&Rule::passes) is not a type then. But
// some compilers, such as Clang, take it as one if constraints leave only one overload.
// A call takes that overload too, so the answer is still right.
template <typename Rule, typename V>
concept cuts = requires { requires !decltype(detail::takes<V>(std::declval<decltype(&Rule::passes)>()))::value; };

// The calls of a rule and of the function in a Satisfies. `keeps` allows a char for a function
// that takes an unsigned char, and a float for one that takes a double, so there is no warning
// here about these two. The same flag warns about a char for a char32_t or an unsigned, so that
// has no warning either. The value is const, so a rule cannot change it. There is no cast to
// bool, because a cast also takes an enum class, where the first name is false. The result is a
// bool here, and not what the rule returns, because that can be a reference to its parameter.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#endif
template <typename Rule>
constexpr bool passes(const auto& v) { return Rule::passes(v) ? true : false; }
template <auto Predicate>
constexpr bool holds(const auto& v) { return Predicate(v); }
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// What requirement() can return: a std::string, a const char* or a std::string_view.
template <typename S>
concept requirement_text = std::convertible_to<S, std::string> || std::convertible_to<S, std::string_view>;

}  // namespace detail

// What a Rule for values of type T must provide. The check is compile-time
// only, so it costs nothing at runtime. A struct that fails it is rejected at
// the `using Quantity = Validated<...>` line, with a message that names the
// missing function (GCC and MSVC give only the line). Not deep inside Validated at the
// first call.
template <typename Rule, typename T>
concept RuleFor = requires(T v) {
    { Rule::passes(v) } -> std::convertible_to<bool>;
    { Rule::requirement() } -> detail::requirement_text;
} && !detail::cuts<Rule, T>;

// Deliberately NOT constexpr. Calling it during constant evaluation is a
// compile error, and Clang prints the template argument in the diagnostic,
// so the build fails with a message like:
//     "non-constexpr function 'rule_violated<AtMost<1000>>' cannot be used
//      in a constant expression"
// GCC 12 and later name the rule in another way: "with Rule = AtMost<1000>".
template <typename Rule>
void rule_violated() {}

template <typename T, RuleFor<T>... Rules>
class Validated;
struct NotNull;
struct Secret;
template <typename T>
std::string describe_value(const T& v);

namespace detail {

template <typename V>
constexpr bool is_validated = false;
template <typename T, RuleFor<T>... Rules>
constexpr bool is_validated<Validated<T, Rules...>> = true;
template <typename T, RuleFor<T>... Rules>
struct held<Validated<T, Rules...>> {
    using type = T;
};
template <typename T, RuleFor<T>... Rules>
constexpr bool known<Validated<T, Rules...>> = known<T>;

template <typename It>
constexpr bool is_utf8(It it, It end);

// The most bytes of a text value that a message shows.
inline constexpr std::size_t shown_bytes = 100;

// The number of bytes in the character at the start of s, if a log must not show
// it, or 0. That is a control character (U+0000..U+001F, U+007F..U+009F), a line
// or paragraph separator (U+2028, U+2029), or a character that changes the
// direction of the text after it (U+061C, U+200E, U+200F, U+202A..U+202E,
// U+2066..U+2069). s is well-formed UTF-8.
constexpr std::size_t hidden_character(std::string_view s) {
    const auto byte = [&](std::size_t i) { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0u; };
    const auto in = [](unsigned b, unsigned lo, unsigned hi) { return b >= lo && b <= hi; };
    if (byte(0) < 0x20 || byte(0) == 0x7F) return 1;
    if (byte(0) == 0xC2 && in(byte(1), 0x80, 0x9F)) return 2;
    if (byte(0) == 0xD8 && byte(1) == 0x9C) return 2;
    if (byte(0) != 0xE2) return 0;
    if (byte(1) == 0x80 && (in(byte(2), 0x8E, 0x8F) || in(byte(2), 0xA8, 0xAE))) return 3;
    return byte(1) == 0x81 && in(byte(2), 0xA6, 0xA9) ? 3 : 0;
}

// Text in quotes, for the error messages. The text can come from outside, so
// a newline must not start a new line in a log, and an escape code must not
// reach a terminal. Each hidden_character, quote and backslash is escaped,
// and so is each byte above 0x7F if the text is not well-formed UTF-8. Text
// that is longer than `limit` is cut, and its size follows. `mark` is the quote.
inline std::string quoted(std::string_view s, std::size_t limit = std::string_view::npos, char mark = '"') {
    const auto byte = [](char c) { return static_cast<unsigned char>(c); };
    const auto continues = [&](char c) { return (byte(c) & 0xC0) == 0x80; };
    std::string_view shown = s.substr(0, limit);
    if (shown.size() < s.size()) {
        // Do not cut a UTF-8 character in two. It has at most 3 bytes after the first.
        std::size_t end = limit;
        while (end > 0 && limit - end < 3 && continues(s[end])) --end;
        if (!continues(s[end])) shown = s.substr(0, end);
    }
    const bool utf8 = is_utf8(shown.begin(), shown.end());
    std::string out(1, mark);
    std::size_t hidden_end = 0;   // the end of the last hidden character
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const unsigned char c = byte(shown[i]);
        if (i >= hidden_end) hidden_end = i + hidden_character(shown.substr(i));
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (shown[i] == mark || c == '\\') { out += '\\'; out += shown[i]; }
        else if (i < hidden_end || (c > 0x7F && !utf8)) {
            constexpr std::string_view hex = "0123456789ABCDEF";
            out += "\\x";
            out += hex[c >> 4];
            out += hex[c & 0xF];
        } else {
            out += shown[i];
        }
    }
    out += mark;
    if (shown.size() < s.size()) out += "... (" + std::to_string(s.size()) + " bytes)";
    return out;
}

// Text that is safe to read: a std::string, a std::string_view, and so on. A
// `const char*` is not in this group, because it may be null. Neither is
// nullptr, which converts to a std::string_view in C++20.
template <typename V>
concept text = std::is_convertible_v<const V&, std::string_view> && !std::is_pointer_v<V> &&
               !std::is_null_pointer_v<V>;

// Text of char8_t: a std::u8string, a std::u8string_view, a const char8_t*, and a Validated
// with a string, or a struct that inherits from that. This looks at the type too, because some
// classes, such as a JSON value, say that they convert to everything.
#if defined(__cpp_char8_t)
template <typename V>
concept char8_text =
    (requires { requires std::is_same_v<typename held<V>::type::value_type, char8_t>; } ||
     requires { requires std::is_same_v<typename V::value_type::value_type, char8_t>; } ||
     std::is_same_v<std::remove_cv_t<std::remove_pointer_t<std::decay_t<typename held<V>::type>>>, char8_t>) &&
    std::is_convertible_v<const V&, std::u8string_view>;
#else
template <typename V>
concept char8_text = false;
#endif

// What a text rule reads: anything that converts to a std::string_view, or char8_text. A
// program can read a char8_t through a pointer to a char, but not at compile time. So there,
// and only there, this makes a copy. (A std::bit_cast, because with a static_cast MSVC 17.6
// gives a char above 0x7F that is not equal to the same one in a literal.)
class utf8_text : public std::string_view {
    char* copy_ = nullptr;

    static constexpr std::string_view view(std::string_view s) { return s; }

public:
    // What the braces of a std::string_view take: Hostname::passes({data, size}).
    using std::string_view::string_view;
    constexpr utf8_text() = default;

    template <typename V>
        requires std::is_convertible_v<V, std::string_view>
    constexpr utf8_text(V&& v) : std::string_view(view(std::forward<V>(v))) {}

#if defined(__cpp_char8_t)
    template <typename V>
        requires (char8_text<V> && !std::is_convertible_v<const V&, std::string_view>)
    constexpr utf8_text(const V& v) {
        const std::u8string_view s = v;
        const char* bytes = nullptr;
        // Not the one of std::. Without optimization, GCC would keep the operator new and delete in
        // the program, and a program with no C++ runtime library would not link.
        if (__builtin_is_constant_evaluated()) {
            copy_ = new char[s.size() + 1];
            for (std::size_t i = 0; i < s.size(); ++i) copy_[i] = std::bit_cast<char>(s[i]);
            bytes = copy_;
        } else {
            bytes = reinterpret_cast<const char*>(s.data());
        }
        static_cast<std::string_view&>(*this) = std::string_view(bytes, s.size());
    }
#endif

    utf8_text(const utf8_text&) = delete;
    utf8_text& operator=(const utf8_text&) = delete;
    constexpr ~utf8_text() {
        if (__builtin_is_constant_evaluated()) delete[] copy_;
    }
};

// So the `using` line can test a rule of a program that calls a text rule: Satisfies<Hostname::passes, "a host">.
template <>
inline constexpr bool known<utf8_text> = true;

// Calls f with the text of v, as a std::string_view. A function that returned the view would
// be wrong: v can convert to an object that owns the text, and that lives only until f returns.
// A V is const, or not if its conversion is not const.
template <typename V>
constexpr auto with_text(V& v, auto f) {
    if constexpr (char8_text<std::remove_const_t<V>>) return f(utf8_text(v));
#if defined(__cpp_char8_t)
    // What converts to a const char8_t*, as a std::string_view takes what converts to a const char*.
    else if constexpr (!std::is_constructible_v<std::string_view, V&> && std::is_convertible_v<V&, const char8_t*>)
        return f(utf8_text(static_cast<const char8_t*>(v)));
#endif
    else return f(std::string_view(v));
}

// Text that a message shows. As for `text`, not a pointer.
template <typename V>
concept shown_text = text<V> || (char8_text<V> && !std::is_pointer_v<V>);

// Text of wchar_t, char16_t or char32_t: a std::wstring, a std::u16string_view, and so on, and
// a Validated with one, or a struct that inherits from that. As for char8_text, this looks at
// the type too.
template <typename V, typename C>
concept views_as = is_character<C> && sizeof(C) > 1 && std::is_convertible_v<const V&, std::basic_string_view<C>>;
template <typename V>
concept wide_text = requires { requires views_as<V, typename V::value_type>; } ||
                    requires { requires views_as<V, typename V::value_type::value_type>; };

// The same text in UTF-8, in quotes. A unit that is not a character becomes U+FFFD. Text with
// more than `limit` units is cut, and its size() follows, because the size rules use that.
// (detail::quoted, because <iomanip> has a std::quoted for a std::string.)
template <typename C>
std::string quoted_wide(std::basic_string_view<C> s, std::size_t limit = std::string_view::npos) {
    std::string utf8;
    std::size_t i = 0;
    while (i < s.size() && i < limit) {
        auto c = static_cast<char32_t>(s[i++]);
        if constexpr (sizeof(C) == 2) {   // UTF-16: two units can be one character
            const auto next = i < s.size() ? static_cast<char32_t>(s[i]) : U'\0';
            if (c >= 0xD800 && c < 0xDC00 && next >= 0xDC00 && next < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (next - 0xDC00);
                ++i;
            }
        }
        if (c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
        const auto add = [&](char32_t byte) { utf8 += static_cast<char>(static_cast<unsigned char>(byte)); };
        if (c < 0x80) {
            add(c);
        } else {
            if (c < 0x800) {
                add(0xC0 | (c >> 6));
            } else {
                if (c < 0x10000) {
                    add(0xE0 | (c >> 12));
                } else {
                    add(0xF0 | (c >> 18));
                    add(0x80 | ((c >> 12) & 0x3F));
                }
                add(0x80 | ((c >> 6) & 0x3F));
            }
            add(0x80 | (c & 0x3F));
        }
    }
    return detail::quoted(utf8) + (i < s.size() ? "... (size " + std::to_string(s.size()) + ")" : "");
}

// A std::filesystem::path. This finds it by its members, as for a duration.
template <typename V>
concept file_path = requires(const V& v) {
    { v.native() } -> std::same_as<const typename V::string_type&>;
    { v.lexically_normal() } -> std::same_as<V>;
};

// A std::chrono::duration. This finds it by its members, because <chrono> adds
// much compile time to a header that does not use it.
template <typename V>
concept duration = requires(const V& v) {
    v.count();
    V::period::num;
    V::period::den;
};

// The unit of a duration, as std::format prints it.
template <auto Num, auto Den>
std::string unit() {
    if constexpr (Num == 1 && Den == 1000000000) return "ns";
    else if constexpr (Num == 1 && Den == 1000000) return "us";
    else if constexpr (Num == 1 && Den == 1000) return "ms";
    else if constexpr (Num == 1 && Den == 1) return "s";
    else if constexpr (Num == 60 && Den == 1) return "min";
    else if constexpr (Num == 3600 && Den == 1) return "h";
    else if constexpr (Num == 86400 && Den == 1) return "d";
    else if constexpr (Den == 1) return "[" + std::to_string(Num) + "]s";
    else return "[" + std::to_string(Num) + "/" + std::to_string(Den) + "]s";
}

// formatted_float: a floating-point number that std::format prints. It finds a
// std::float16_t too, which std::to_string does not take.
// date: a std::chrono::time_point or a calendar type, such as a year_month_day, that
// std::format prints. This finds them by their members, as for a duration.
#if defined(__cpp_lib_format)
template <typename V>
concept formatted_float = std::is_floating_point_v<V> && std::is_default_constructible_v<std::formatter<V, char>>;
template <typename V>
concept date = std::is_trivially_copyable_v<V> && std::is_default_constructible_v<std::formatter<V, char>> &&
               (requires(const V& v) { v.time_since_epoch(); } || requires(const V& v) { { v.ok() } -> std::same_as<bool>; });
#else
template <typename V>
concept formatted_float = false;
template <typename V>
concept date = false;
#endif

// True for Secret, and for a combinator that has it.
template <typename Rule>
constexpr bool is_secret = std::is_same_v<Rule, Secret>;
template <template <typename...> typename Combinator, typename... Rules>
constexpr bool is_secret<Combinator<Rules...>> = (is_secret<Rules> || ...);

// True for a Validated type with the rule Secret, for one whose T is such a type, and for
// a struct that inherits from one of these. Not if the struct has a second Validated base
// or if the base is private: C++ then cannot tell which rules it has.
template <typename V>
struct finds_secret;
template <typename T, RuleFor<T>... Rules>
std::disjunction<std::bool_constant<(is_secret<Rules> || ...)>, finds_secret<T>> secret_in(const Validated<T, Rules...>&);
template <typename V>
constexpr bool has_secret = requires(const V& v) { requires decltype(detail::secret_in(v))::value; };
template <typename V>
struct finds_secret : std::bool_constant<has_secret<V>> {};

// True for a value whose rules decide if a message can show it. Not for a struct that
// inherits from a Validated with no secret: it converts as C++ says, and it can have a
// conversion of its own.
template <typename V>
constexpr bool has_own_rules = is_validated<V> || has_secret<V>;

// True for a bool, and for a class that converts to one, such as an element of a
// std::vector<bool>. For a class that converts to an int, C++ takes the second function.
std::true_type  is_truth(bool);
std::false_type is_truth(int);
template <typename V>
concept truth = requires(const V& v) { requires decltype(detail::is_truth(v))::value; };

// A value as text, for the error messages. Floating point uses std::format
// when the library has it: 1e9 prints as "1e+09" and 0.1 as "0.1", not as
// "1000000000.000000" and "0.100000". A bool prints as "true" or "false". Other
// numbers use std::to_string. Integers print the same either way, and std::to_string
// also accepts a type that converts to a number. A Validated prints as its T, or as
// "(secret)" if it has the rule Secret. A char prints
// as a character: 'x'. An int8_t and a uint8_t are other types, and print as
// numbers. An enum class prints as its number, because C++20 cannot read the name
// of an enumerator. Text prints in quotes, and a null pointer as "null". A
// duration prints as its count and its unit: "1500ms". Anything else prints with
// its describe_value, without the word "value". If it has none, "(no text)".
template <typename V>
std::string to_text(const V& v) {
#if defined(__cpp_lib_format)
    if constexpr (formatted_float<V>) {
        return std::format("{}", v);
    } else
#endif
    if constexpr (has_secret<V>) {
        return "(secret)";
    } else if constexpr (is_validated<V>) {
        return to_text(v.get());
    } else if constexpr (std::is_null_pointer_v<V>) {
        return "null";
    } else if constexpr (std::is_same_v<V, char>) {
        return quoted({&v, 1}, 1, '\'');
    } else if constexpr (shown_text<V>) {
        return with_text(v, [](std::string_view s) { return quoted(s); });
    } else if constexpr (std::is_convertible_v<const V&, const char*>) {
        const char* const p = v;
        return p == nullptr ? "null" : to_text(std::string_view(p));
    } else if constexpr (char8_text<V>) {   // a const char8_t*
        return v == nullptr ? "null" : with_text(v, [](std::string_view s) { return quoted(s); });
    } else if constexpr (std::is_enum_v<V>) {
        return std::to_string(static_cast<std::underlying_type_t<V>>(v));
    } else if constexpr (duration<V>) {
        return to_text(v.count()) + unit<V::period::num, V::period::den>();
    } else if constexpr (requires { std::to_string(v); }) {
        if constexpr (truth<V>) return v ? "true" : "false";
        else return std::to_string(v);
#if defined(__cpp_lib_format)
    } else if constexpr (date<V>) {
        return std::format("{}", v);
#endif
    } else {
        const std::string message = describe_value(v);
        if (message == "value") return "(no text)";
        return message.starts_with("value ") ? message.substr(6) : message;
    }
}

}  // namespace detail

// The error message prints the value when it is a number, an enum or a
// duration, and quotes it when it is text (std::string, std::string_view, std::u8string,
// std::wstring, std::filesystem::path). Otherwise it says only "value" (structs, see Slice in
// examples/domain.hpp, pointers, and a type with the rule Secret). For a type of your own, write a
// function describe_value in its namespace. The messages use that one.
template <typename T>
std::string describe_value(const T& v) {
    if constexpr (detail::has_secret<T>) {
        return "value";
    } else if constexpr (detail::is_validated<T>) {
        return describe_value(v.get());
    } else if constexpr (detail::shown_text<T>) {
        return "value " + detail::with_text(v, [](std::string_view s) { return detail::quoted(s, detail::shown_bytes); });
    } else if constexpr (requires { requires detail::views_as<T, typename T::value_type>; }) {
        return "value " + detail::quoted_wide<typename T::value_type>(v, detail::shown_bytes);
    } else if constexpr (detail::wide_text<T>) {
        return "value " + detail::quoted_wide<typename T::value_type::value_type>(v, detail::shown_bytes);
    } else if constexpr (detail::file_path<T>) {
        // Not its u8string(): on Windows that can throw for a name that is not valid UTF-16.
        return describe_value(v.native());
    } else if constexpr (requires { std::to_string(v); } || std::is_enum_v<T> || detail::duration<T> || detail::date<T> ||
                         detail::formatted_float<T>) {
        return "value " + detail::to_text(v);
    } else {
        return "value";
    }
}

namespace detail {

template <typename Rule>
std::string requirement_of() {
    if constexpr (std::is_convertible_v<decltype(Rule::requirement()), std::string>) return Rule::requirement();
    else return std::string(std::string_view(Rule::requirement()));
}

// The message for a value that fails Rule. A rule can make the whole message
// from the value, with a function `failure`. Each, Sorted and Unique do, to say which element.
// The last two also take the Rule: one that inherits from them has its own text.
template <typename Rule, bool Hide>
std::string failure(const auto& v) {
    if constexpr (requires { Rule::template failure<Hide, Rule>(v); }) {
        return Rule::template failure<Hide, Rule>(v);
    } else if constexpr (requires { Rule::template failure<Hide>(v); }) {
        return Rule::template failure<Hide>(v);
    } else {
        return (Hide ? "value" : describe_value(v)) + ": expected " + requirement_of<Rule>();
    }
}

// The same for violations(), which can have more than one message for a rule. A
// rule gives them with a function `failures`. Each does, one for each element.
template <typename Rule, bool Hide>
void failures(const auto& v, auto add) {
    if constexpr (requires { Rule::template failures<Hide>(v, add); }) Rule::template failures<Hide>(v, add);
    else add(failure<Rule, Hide>(v));
}

// The most elements that Each names. A list from outside can have a million.
inline constexpr std::size_t shown_elements = 10;

}  // namespace detail

// True if Rule is one of Others. Rules are compared as types, so Between<0, 100>
// and the pair AtLeast<0>, AtMost<100> count as different rules.
template <typename Rule, typename... Others>
constexpr bool one_of = (std::is_same_v<Rule, Others> || ...);

template <std::integral U>
struct FitsIn;

namespace detail {

// A built-in number: an integer (__int128 also) or a floating-point type.
template <typename N>
concept number = !std::is_class_v<N> && requires(N n) { n * 1; };

template <typename T, RuleFor<T>... Rules>
void takes_validated(const Validated<T, Rules...>&);



// An enum with a fixed underlying type, such as an enum class. The braces do not allow an
// enum without one: there, a cast of a number that is too large is undefined behavior.
template <typename T>
concept fixed_enum = std::is_enum_v<T> && requires { T{0}; };

// The number that `parse` reads for a T: a T, or the underlying type of an enum.
template <typename T>
struct number_for {
    using type = T;
};
template <fixed_enum T>
struct number_for<T> {
    using type = std::underlying_type_t<T>;
};

// A number type that std::from_chars can read. Not char or bool, because the
// text for one of those is not clearly a number.
template <typename N>
concept readable = std::is_arithmetic_v<N> && !std::same_as<N, bool> && !std::same_as<N, char> &&
                   requires(const char* p, N& n) { std::from_chars(p, p, n); };
// Only an integer has another base than 10.
template <typename T, int Base = 10>
concept parsable = readable<typename number_for<T>::type> &&
                   (Base == 10 || (std::is_integral_v<typename number_for<T>::type> && Base >= 2 && Base <= 36));

// Reads a number. The whole text must be the number.
template <int Base, parsable<Base> T>
constexpr std::errc read_number(std::string_view text, T& v) {
    typename number_for<T>::type n{};
    const char* const end = text.data() + text.size();
    std::from_chars_result result{};
    if constexpr (Base == 10) result = std::from_chars(text.data(), end, n);
    else result = std::from_chars(text.data(), end, n, Base);
    v = static_cast<T>(n);
    return result.ptr == end ? result.ec : std::errc::invalid_argument;
}

// Text that can be null, such as the one from std::getenv.
template <int Base, parsable<Base> T>
constexpr std::errc read_number(const char* text, T& v) {
    return text == nullptr ? std::errc::invalid_argument : detail::read_number<Base>(std::string_view(text), v);
}

// What read_number expected, for the message.
template <int Base, parsable<Base> T>
std::string number_requirement(std::errc error) {
    using N = typename number_for<T>::type;
    const bool too_large = error == std::errc::result_out_of_range;
    if constexpr (std::is_integral_v<N>) {
        if (too_large) return FitsIn<N>::requirement();
        const std::string number = std::is_signed_v<N> ? "a whole number" : "a whole number >= 0";
        return Base == 10 ? number : number + " in base " + std::to_string(Base);
    } else {
        return too_large ? "a number that its type can hold" : "a number";
    }
}

// U is not T, reads as a number, and converts to T, which is an integer. The
// conversion can change the value, so Validated runs FitsIn<T> before it. The
// unary plus finds the number that a U holds.
template <typename U, typename T>
concept reads_as_number =
    std::is_integral_v<T> && !std::same_as<U, T> && std::convertible_to<const U&, T> &&
    requires(const U& u) { requires number<decltype(+u)>; };

// A long, a double or an unscoped enum. Functions take it by value, because it
// can be a field of a packed struct, and a reference to that is misaligned.
template <typename U, typename T>
concept other_number = !std::is_class_v<U> && reads_as_number<U, T>;

// A std::atomic<int> or a Validated<int>. Functions take it by reference,
// because a std::atomic cannot be copied. A Validated with the same T is not
// in this group, because its rules decide that conversion.
template <typename U, typename T>
concept number_holder =
    std::is_class_v<U> && !requires(const U& u) { detail::takes_validated<T>(u); } && reads_as_number<U, T>;

// A C string, when T is a class that takes one: a std::string, a std::wstring, a
// std::filesystem::path, and so on. It can be null: std::getenv gives that for a
// variable that is not set. Most of these classes then read through the pointer.
template <typename U, typename T>
concept c_string = std::is_class_v<T> && std::is_pointer_v<U> && is_character<std::remove_cv_t<std::remove_pointer_t<U>>> &&
                   std::convertible_to<U, T>;

// Text of any character type: also a std::wstring and a std::u16string_view.
template <typename T>
concept any_text = text<T> || requires { typename T::traits_type; typename T::value_type; };

// An integer, when T is an enum class.
template <typename U, typename T>
concept enum_number = fixed_enum<T> && std::integral<U> && !std::same_as<U, bool>;

// What becomes a T after one rule of its own, and the rule: a number must be
// representable in T, or in the underlying type of an enum. A C string must not be null.
template <typename U, typename T>
concept raw_input = other_number<U, T> || c_string<U, T> || enum_number<U, T>;
template <typename T, typename U>
struct first_rule {
    using type = FitsIn<T>;
};
template <typename T, std::integral U>
    requires std::is_enum_v<T>
struct first_rule<T, U> {
    using type = FitsIn<std::underlying_type_t<T>>;
};
template <typename T, typename C>
struct first_rule<T, C*> {
    using type = NotNull;
};

// A pointer, when T is bool. C++ makes `true` of each one that is not null, and so
// of the text "false". A function and a Validated pointer convert in the same way.
// And a nullptr, a NULL or a 0, when T is text. A std::string takes it as a null
// pointer, and throws. (From C++23 it does not take a nullptr.)
template <typename U, typename T>
concept wrong_input =
    (std::is_same_v<T, bool> && !std::is_same_v<U, T> && std::convertible_to<const U&, T> &&
     !reads_as_number<U, T> && !requires(const U& u) { detail::takes_validated<T>(u); }) ||
    (any_text<T> && (std::is_null_pointer_v<U> || (number<U> && !std::convertible_to<const U&, T>)));

// A Validated whose value converts to T: a std::shared_ptr<Account> for a
// std::shared_ptr<const Account>. Not a C string, because it can be null.
template <typename U, typename T>
concept holds_related = is_validated<U> && std::convertible_to<const typename U::value_type&, T> &&
                        !c_string<typename U::value_type, T>;

// A std::string, a std::wstring, and so on.
template <typename T>
constexpr bool is_string = false;
template <typename C, typename Allocator>
constexpr bool is_string<std::basic_string<C, std::char_traits<C>, Allocator>> = true;

// The view of a string: a std::string_view for a std::string, and a std::wstring_view for a
// std::wstring. It has the same text, so it passes the same rules. For another class, a
// std::string_view.
template <typename T>
struct view_of {
    using type = std::string_view;
};
template <typename C, typename Traits, typename Allocator>
struct view_of<std::basic_string<C, Traits, Allocator>> {
    using type = std::basic_string_view<C, Traits>;
};
template <typename T>
concept has_view = (text<T> || is_string<T>) && !std::same_as<T, typename view_of<T>::type>;

// T is the view of the string in U, a Validated without the rule Secret.
template <typename U, typename T>
concept views = is_validated<U> && is_string<typename held<U>::type> && !has_secret<U> &&
                std::same_as<T, typename view_of<typename held<U>::type>::type>;

// Text that converts to a T only through a view, such as a std::string_view for a std::string.
template <typename U, typename T>
concept text_for = has_view<T> && !std::is_pointer_v<U> && !std::is_null_pointer_v<U> &&
                   std::convertible_to<const U&, typename view_of<T>::type> && std::constructible_from<T, typename view_of<T>::type>;

// What else becomes a T, and is not a T: a text_for it, and a Validated
// with another T. That one can convert by itself, but the messages must see its rule
// Secret. A Validated with the same T is not in this group, as for a number_holder. Neither
// is one that T views: it converts by itself, and Clang can then see that the view refers
// to it.
template <typename U, typename T>
concept other_value =
    !reads_as_number<U, T> && !wrong_input<U, T> && !requires(const U& u) { detail::takes_validated<T>(u); } &&
    (std::convertible_to<const U&, T> ? has_own_rules<U> && !views<U, T>
                                      : holds_related<U, T> || text_for<U, T>);

// A Validated that holds text: a std::string, a std::string_view, a const char*. And a
// secret struct that converts to one of the last two.
template <typename U>
concept validated_text =
    has_own_rules<U> && (std::convertible_to<const U&, std::string_view> || std::convertible_to<const U&, const char*> ||
                         requires(const U& u) { requires std::is_convertible_v<decltype(u.get()), std::string_view>; });
// The text that `parse` takes. A class needs a `const` conversion to it.
template <typename U>
concept number_text = std::convertible_to<const U&, const char*> || std::convertible_to<const U&, std::string_view> || validated_text<U>;

// The same text as `parse` gets.
template <number_text U>
constexpr auto text_in(const U& u) {
    // A pointer can be null. Of a class, take the whole text, and not up to a '\0'.
    if constexpr (std::convertible_to<const U&, std::string_view> && !std::is_pointer_v<U> && !std::is_null_pointer_v<U>) {
        const std::string_view view = u;
        return view;
    } else if constexpr (std::convertible_to<const U&, const char*>) {
        const char* pointer = u;
        return pointer;
    } else {
        return u.get();
    }
}

// True for a rule that says the same about a pointer and about the pointer that it
// converts to: NotNull, Secret and Tag. Another rule can read the object or the
// address, and a pointer to a base class can give another answer.
template <typename Rule>
constexpr bool for_any_pointer = std::is_same_v<Rule, NotNull> || std::is_same_v<Rule, Secret>;

// True if no null pointer passes Rule: for NotNull, and for a Named, an AllOf or an AnyOf
// that has it (see below).
template <typename Rule>
constexpr bool excludes_null = std::is_same_v<Rule, NotNull>;

// A pointer or a smart pointer. A std::function can be null too, but it has no ->.
template <typename T>
concept has_arrow = std::is_pointer_v<T> || requires(const T& p) { p.operator->(); };

// True if v failed Rule because it is null.
template <typename Rule>
constexpr bool failed_for_null([[maybe_unused]] const auto& v) {
    if constexpr (excludes_null<Rule>) return !(v != nullptr);
    else return false;
}

// Two raw pointers, or two smart pointers of the same template with element types
// that convert: an Account* and a const Account*, or a std::shared_ptr of each.
template <typename From, typename To>
constexpr bool both_pointers = std::is_pointer_v<From> && std::is_pointer_v<To>;
template <template <typename...> typename Pointer, typename... From, typename... To>
constexpr bool both_pointers<Pointer<From...>, Pointer<To...>> =
    requires { requires std::convertible_to<typename Pointer<From...>::element_type*, typename Pointer<To...>::element_type*>; };

// A reference that lets the caller change what it refers to. The elements of a
// const std::span<int> are such references, and those of a const std::vector<int>
// are not.
template <typename Reference>
concept writable = std::is_lvalue_reference_v<Reference> && !std::is_const_v<std::remove_reference_t<Reference>>;

// True if a cast of n to U keeps the value. For a floating-point n, that
// means a whole number in range. NaN and infinity are not representable.
template <std::integral U, number N>
constexpr bool representable(N n) {
    if constexpr (requires { n % n; }) {
        const U u = static_cast<U>(n);
        return static_cast<N>(u) == n && (u < U{}) == (n < N{});
    } else {
        // A cast from floating point is undefined behavior when the value is
        // out of range, so test the range first. `end` is one more than the
        // largest U. It is a power of two, so it is exact.
        using F = std::common_type_t<N, double>;
        constexpr F first = static_cast<F>((std::numeric_limits<U>::min)());
        constexpr F end   = static_cast<F>(+(std::numeric_limits<U>::max)() / 2 + 1) * 2;   // + for a bool
        const F f = static_cast<F>(n);
        return f >= first && f < end && static_cast<F>(static_cast<U>(f)) == f;
    }
}

}  // namespace detail

namespace detail {

// A template, because this header has only the declaration of std::ostream.
void print_secret(auto& os) { os << "(secret)"; }

}  // namespace detail

template <typename T, int Base = 10>
    requires detail::parsable<T, Base>
struct ReadsAs;

namespace detail {

template <typename... Rules>
std::string type_requirement();

}  // namespace detail

template <typename T, RuleFor<T>... Rules>   // every Rule must satisfy RuleFor<T>
class Validated {
    // How a function takes a T that it only reads. A number goes by value, for a
    // field of a packed struct, as in detail::other_number.
    using argument = std::conditional_t<std::is_scalar_v<T>, T, const T&>;

    T value_;

    // True if the messages must not show the value: this type has the rule
    // Secret, or the value comes from a type that has it.
    template <typename From>
    static constexpr bool hides = (detail::is_secret<Rules> || ...) || detail::has_secret<From>;

    // The rule for a number of another type or a C string, before it becomes a T.
    template <typename U>
    using First = typename detail::first_rule<T, U>::type;

    // True if NotNull is in the list of rules, or in one of them: Named<NotNull, "an account">.
    static constexpr bool not_null = (detail::excludes_null<Rules> || ...);

    // True if a Validated<From, Proven...> has every rule of this type, and does
    // not lose the rule Secret.
    template <typename From, typename... Proven>
    static constexpr bool proves =
        (one_of<Rules, Proven...> && ...) && (hides<T> || !detail::has_secret<Validated<From, Proven...>>);

    // True if it also has the same T, or both are pointers. Then it converts by itself.
    template <typename From, typename... Proven>
    static constexpr bool widens =
        proves<From, Proven...> &&
        (std::is_same_v<From, T> || (detail::both_pointers<From, T> && std::is_convertible_v<From, T> &&
                                     (detail::for_any_pointer<Rules> && ...)));

    // True if T is a class, and the rule Secret is not in the list.
    static constexpr bool open_class = std::is_class_v<T> && !hides<T>;

    // Runs one rule. Fails the build at compile time, throws at runtime.
    template <typename Rule, bool Hide>
    static constexpr void enforce([[maybe_unused]] const auto& v) {
#if defined(__cpp_exceptions)
        if (std::optional<std::string> reason; fails<Rule, Hide>(v, reason)) throw std::invalid_argument(*reason);
#else
        // A static_assert, because Clang 20 and older reject a `throw` here even
        // when nothing uses this function.
        static_assert(!std::is_same_v<Rule, Rule>,
                      "the throwing constructor needs exceptions: use try_from, check or violation");
#endif
    }

    // The message for a rule that fails. Fails the build at compile time, because
    // it needs std::to_string or std::format, and neither one is constexpr.
    template <typename Rule, bool Hide>
    static constexpr std::string message(const auto& v) {
        if (std::is_constant_evaluated()) rule_violated<Rule>();
        return detail::failure<Rule, Hide>(v);
    }

    // Runs one rule. Returns true and sets `reason` if the rule fails.
    template <typename Rule, bool Hide>
    static constexpr bool fails(const auto& v, std::optional<std::string>& reason) {
        if (detail::passes<Rule>(v)) return false;
        reason = message<Rule, Hide>(v);
        return true;
    }

    // Converts a number of another type or a C string to T. Fails if T cannot
    // represent the number, or if the C string is null.
    template <bool Hide>
    static constexpr T converted(auto raw) {
        enforce<First<decltype(raw)>, Hide>(raw);
        return static_cast<T>(raw);
    }

    // Makes a T of a detail::other_value.
    template <typename U>
    static constexpr T copied(const U& u) {
        if constexpr (std::is_arithmetic_v<T> && detail::is_validated<U>) return static_cast<T>(u.get());   // a double for a float: no warning
        else if constexpr (std::convertible_to<const U&, T>) return u;
        else if constexpr (detail::holds_related<U, T>) return u.get();
        else return T(typename detail::view_of<T>::type(u));
    }

    // Runs every rule in order. The comma fold expands to
    //     enforce<Rule1>(v), enforce<Rule2>(v), ...
    template <bool Hide>
    static constexpr T checked(T v) {
        (enforce<Rules, Hide>(v), ...);
        return v;   // a move, as for any parameter
    }

    // Runs only the rules that a Validated<T, Proven...> did not already run.
    template <typename... Proven>
    static constexpr T checked_beyond(T v) {
        ([&] {
            if constexpr (!one_of<Rules, Proven...>) enforce<Rules, hides<Validated<T, Proven...>>>(v);
        }(), ...);
        return v;
    }

    // Runs every rule in order. Returns the message of the first one that fails.
    template <bool Hide>
    static constexpr std::optional<std::string> first_failure(const T& v) {
        std::optional<std::string> reason;
        static_cast<void>((fails<Rules, Hide>(v, reason) || ...));
        return reason;
    }

    // The same for a number of another type or a C string. This calls `passes`
    // here, and not in `fails`, so that GCC sees that no null pointer gets to T.
    template <bool Hide>
    static constexpr std::optional<std::string> first_failure_of(auto raw) {
        using Rule = First<decltype(raw)>;
        if (!Rule::passes(raw)) return message<Rule, Hide>(raw);
        return first_failure<Hide>(static_cast<T>(raw));
    }

    // Calls visit with the type of each rule that fails and is not in Proven.
    // Stops if NotNull fails, because the rules after it read through the pointer. The
    // same for a rule that has NotNull in it, if the pointer is null.
    template <typename... Proven>
    static constexpr void visit_failures(const T& v, auto&& visit) {
        [[maybe_unused]] const auto stops = [&]<typename Rule>([[maybe_unused]] std::type_identity<Rule> type) {
            if constexpr (one_of<Rule, Proven...>) {
                return false;
            } else {
                if (detail::passes<Rule>(v)) return false;
                visit(type);
                return detail::failed_for_null<Rule>(v);
            }
        };
        static_cast<void>((stops(std::type_identity<Rules>{}) || ...));
    }

    // The message of each of those rules.
    template <bool Hide, typename... Proven>
    static constexpr std::vector<std::string> all_failures(const T& v) {
        std::vector<std::string> reasons;
        visit_failures<Proven...>(v, [&]<typename Rule>(std::type_identity<Rule>) {
            if (std::is_constant_evaluated()) rule_violated<Rule>();
            detail::failures<Rule, Hide>(v, [&](std::string reason) { reasons.push_back(std::move(reason)); });
        });
        return reasons;
    }

    // The same for a number of another type or a C string. If it cannot become a
    // T, that is the only message, because the rules take a T.
    template <bool Hide>
    static constexpr std::vector<std::string> all_failures_of(auto raw) {
        using Rule = First<decltype(raw)>;
        if (!Rule::passes(raw)) return {message<Rule, Hide>(raw)};
        return all_failures<Hide>(static_cast<T>(raw));
    }

    // For for_each_violation: visit takes an object of the type of the rule.
    template <typename... Proven>
    static constexpr void visit_rules(const T& v, auto& visit) {
        visit_failures<Proven...>(v, [&]<typename Rule>(std::type_identity<Rule>) { visit(Rule{}); });
    }
    static constexpr void visit_rules_of(auto raw, auto& visit) {
        using Rule = First<decltype(raw)>;
        if (Rule::passes(raw)) visit_rules<>(static_cast<T>(raw), visit);
        else visit(Rule{});
    }

    // For the functions with `parse` in the name. Reads the text as a number, and returns
    // the reason if it is not one.
    template <bool Hide, int Base>
    static constexpr std::optional<std::string> unreadable(std::string_view text, T& v) requires detail::parsable<T, Base> {
        const std::errc error = detail::read_number<Base>(text, v);
        if (error == std::errc{}) return std::nullopt;
        return (Hide ? "value" : describe_value(text)) + ": expected " + detail::number_requirement<Base, T>(error);
    }
    template <bool Hide, int Base>
    static constexpr std::optional<std::string> unreadable(const char* text, T& v) requires detail::parsable<T, Base> {
        if (text == nullptr) return detail::failure<NotNull, Hide>(text);
        return unreadable<Hide, Base>(std::string_view(text), v);
    }
    // The reason that parse<Base>(text) fails.
    template <int Base>
    static constexpr std::optional<std::string> parse_failure(const auto& text, T& v) {
        constexpr bool hide = hides<std::remove_cvref_t<decltype(text)>>;
        if (auto reason = unreadable<hide, Base>(detail::text_in(text), v)) return reason;
        return first_failure<hide>(v);
    }

    struct already_checked {};
    constexpr Validated(T v, already_checked) : value_(std::move(v)) {}

#if defined(__cpp_lib_expected)
    template <bool Hide>
    static constexpr std::expected<Validated, std::string> check_value(T v) {
        if (auto reason = first_failure<Hide>(v)) return std::unexpected(std::move(*reason));
        return Validated{std::move(v), already_checked{}};
    }
    template <bool Hide>
    static constexpr std::expected<Validated, std::string> check_raw(auto raw) {
        using Rule = First<decltype(raw)>;
        if (!Rule::passes(raw)) return std::unexpected(message<Rule, Hide>(raw));
        return check_value<Hide>(static_cast<T>(raw));
    }
#endif

    // A conversion between two Validated types moves the value out of its
    // parameter.
    template <typename U, RuleFor<U>... Others>
    friend class Validated;

public:
    // The type and its rules, for code that reads them (a schema generator,
    // for example). Visit the rules with a lambda that takes a std::tuple.
    using value_type = T;
    using rules      = std::tuple<Rules...>;

    // What the rules ask for, for --help or for a hint in a form: "> 0 and <= 1000".
    [[nodiscard]] static std::string requirement() { return detail::type_requirement<Rules...>(); }

    // Throwing constructor. `explicit`, so a raw T never becomes a Validated by
    // accident. Every conversion is a visible decision to run the checks.
    // Takes T by value and moves it, so T can be a std::unique_ptr. With a
    // std::string_view or a std::span, Clang warns if the text or the list goes away first.
    constexpr explicit Validated(T v VETTED_LIFETIMEBOUND) : value_(checked<hides<T>>(std::move(v))) {}

    // The same for a number of another type, when T is an integer or an enum. A value that
    // T cannot represent fails, and the message has the value as it came in:
    // "value 65537: expected representable in a signed 16-bit integer". Each
    // function below has these two forms too. The first one also takes a C string,
    // when T is a class. A null pointer fails: "value: expected not null". The
    // second one reads `u` one time, because `u` can be a std::atomic.
    template <detail::raw_input<T> U>
    constexpr explicit Validated(U u) : value_(checked<hides<U>>(converted<hides<U>>(+u))) {}
    template <detail::number_holder<T> U>
    constexpr explicit Validated(const U& u) : value_(checked<hides<U>>(converted<hides<U>>(+u))) {}

    // The same for a std::string_view, when T is a std::string. It copies the
    // text. It also takes a Validated with another T that converts to this one.
    // Each function below has this form too.
    template <detail::other_value<T> U>
    constexpr explicit Validated(const U& u) : value_(checked<hides<U>>(copied(u))) {}

    // Not for a pointer when T is bool: the text "false" would be true. And not for
    // a nullptr, NULL or 0 when T is text.
    template <detail::wrong_input<T> U> explicit Validated(const U&) = delete;
    template <detail::wrong_input<T> U> static void try_from(const U&) = delete;
    template <detail::wrong_input<T> U> static void violation(const U&) = delete;
    template <detail::wrong_input<T> U> static void violations(const U&) = delete;
    template <detail::wrong_input<T> U> static void for_each_violation(const U&, auto&&) = delete;
#if defined(__cpp_lib_expected)
    template <detail::wrong_input<T> U> static void (check)(const U&) = delete;
#endif

    // Non-throwing constructor, for input you do not trust.
    [[nodiscard]] static constexpr std::optional<Validated> try_from(T v VETTED_LIFETIMEBOUND) {
        if ((detail::passes<Rules>(v) && ...)) {
            return Validated{std::move(v), already_checked{}};
        }
        return std::nullopt;
    }

    template <detail::raw_input<T> U>
    [[nodiscard]] static constexpr std::optional<Validated> try_from(U u) {
        if (!First<U>::passes(+u)) return std::nullopt;
        return try_from(static_cast<T>(u));
    }
    template <detail::number_holder<T> U>
    [[nodiscard]] static constexpr std::optional<Validated> try_from(const U& u) { return try_from(+u); }
    template <detail::other_value<T> U>
    [[nodiscard]] static constexpr std::optional<Validated> try_from(const U& u) { return try_from(copied(u)); }

    // The same for a number as text: Quantity::parse("250"). The whole text must
    // be the number, as std::from_chars reads it: with no space and no plus sign.
    // Returns std::nullopt if it is not, if T cannot hold it, or if a rule fails.
    [[nodiscard]] static constexpr std::optional<Validated> parse(std::string_view text) requires detail::parsable<T> {
        return parse<10>(text);
    }
    // A null pointer fails too: Port::parse(std::getenv("PORT")).
    [[nodiscard]] static constexpr std::optional<Validated> parse(const char* text) requires detail::parsable<T> {
        return parse<10>(text);
    }
    // The base is 10. For an integer it can be 2 to 36: Color::parse<16>("ff8800"),
    // with no 0x in front. This is one template for all text, and not a default for Base
    // in the two functions above: with that, Clang 21 crashes on parse(5).
    template <int Base, detail::number_text U>
    [[nodiscard]] static constexpr std::optional<Validated> parse(const U& text) requires detail::parsable<T, Base> {
        T v{};
        if (detail::read_number<Base>(detail::text_in(text), v) != std::errc{}) return std::nullopt;
        return try_from(v);
    }

    // The reason that parse(text) fails, or std::nullopt if it does not:
    // "value \"abc\": expected a whole number". If the text is a number, this is
    // violation() of the number: "value 5000: expected <= 1000".
    [[nodiscard]] static constexpr std::optional<std::string> parse_violation(std::string_view text) requires detail::parsable<T> {
        return parse_violation<10>(text);
    }
    [[nodiscard]] static constexpr std::optional<std::string> parse_violation(const char* text) requires detail::parsable<T> {
        return parse_violation<10>(text);
    }
    // For validated text. The message must not show it if it has the rule Secret.
    template <detail::validated_text U>
    [[nodiscard]] static constexpr std::optional<std::string> parse_violation(const U& text) requires detail::parsable<T> {
        return parse_violation<10>(text);
    }
    template <int Base, detail::number_text U>
    [[nodiscard]] static constexpr std::optional<std::string> parse_violation(const U& text)
        requires detail::parsable<T, Base>
    {
        T v{};
        return parse_failure<Base>(text, v);
    }

    // The message of every rule that fails for the number, as violations() of it. If the
    // text is not a number, or T cannot hold it, that is the only message. For the codes of
    // these rules, see for_each_parse_violation below.
    [[nodiscard]] static constexpr std::vector<std::string> parse_violations(std::string_view text) requires detail::parsable<T> {
        return parse_violations<10>(text);
    }
    [[nodiscard]] static constexpr std::vector<std::string> parse_violations(const char* text) requires detail::parsable<T> {
        return parse_violations<10>(text);
    }
    template <detail::validated_text U>
    [[nodiscard]] static constexpr std::vector<std::string> parse_violations(const U& text) requires detail::parsable<T> {
        return parse_violations<10>(text);
    }
    template <int Base, detail::number_text U>
    [[nodiscard]] static constexpr std::vector<std::string> parse_violations(const U& text)
        requires detail::parsable<T, Base>
    {
        T v{};
        if (auto reason = unreadable<hides<U>, Base>(detail::text_in(text), v)) return {std::move(*reason)};
        return all_failures<hides<U>>(v);
    }

    // The reason for a failure, with no exception. Runs the rules in order
    // and returns the message of the first rule that fails, in the same text
    // as the exception: "value 5000: expected <= 1000". Returns std::nullopt
    // if every rule passes. A passing constant gives std::nullopt at compile
    // time. A failing constant fails the build and names the rule, as the
    // constructor does.
    [[nodiscard]] static constexpr std::optional<std::string> violation(argument v) {
        return first_failure<hides<T>>(v);
    }

    template <detail::raw_input<T> U>
    [[nodiscard]] static constexpr std::optional<std::string> violation(U u) { return first_failure_of<hides<U>>(+u); }
    template <detail::number_holder<T> U>
    [[nodiscard]] static constexpr std::optional<std::string> violation(const U& u) {
        return first_failure_of<hides<U>>(+u);
    }
    template <detail::other_value<T> U>
    [[nodiscard]] static constexpr std::optional<std::string> violation(const U& u) {
        return first_failure<hides<U>>(copied(u));
    }

    // The same for narrowing. Runs only the rules the other type lacks.
    template <RuleFor<T>... Proven>
    [[nodiscard]] static constexpr std::optional<std::string> violation(const Validated<T, Proven...>& other) {
        std::optional<std::string> reason;
        [[maybe_unused]] constexpr bool hide = hides<Validated<T, Proven...>>;
        static_cast<void>(((!one_of<Rules, Proven...> && fails<Rules, hide>(other.get(), reason)) || ...));
        return reason;
    }

    // The message of every rule that fails, to show all the problems at one
    // time. For Each, a message for each element that fails, up to 10, and then
    // their count. Empty if the value passes. It does not stop at the first failure,
    // so each rule must be safe for a value that failed the rules before it.
    // NotNull is the exception, also in a Named or an AllOf: the rules after it do
    // not run on a null pointer.
    [[nodiscard]] static constexpr std::vector<std::string> violations(argument v) { return all_failures<hides<T>>(v); }
    template <detail::raw_input<T> U>
    [[nodiscard]] static constexpr std::vector<std::string> violations(U u) { return all_failures_of<hides<U>>(+u); }
    template <detail::number_holder<T> U>
    [[nodiscard]] static constexpr std::vector<std::string> violations(const U& u) {
        return all_failures_of<hides<U>>(+u);
    }
    template <detail::other_value<T> U>
    [[nodiscard]] static constexpr std::vector<std::string> violations(const U& u) {
        return all_failures<hides<U>>(copied(u));
    }
    template <RuleFor<T>... Proven>
    [[nodiscard]] static constexpr std::vector<std::string> violations(const Validated<T, Proven...>& other) {
        return all_failures<hides<Validated<T, Proven...>>, Proven...>(other.get());
    }

    // Calls visit(rule) for the same rules in the same order, with an object of
    // the type of the rule. Use it for an error code or a translated message:
    //
    //     template <auto Max> std::string code(AtMost<Max>) { return "too_large"; }
    //     std::string code(auto) { return "invalid"; }   // any other rule
    //
    //     Quantity::for_each_violation(5000, [&](auto rule) { codes.push_back(code(rule)); });
    //
    // If T cannot represent a number of another type, `rule` is a FitsIn<T>. For a
    // null C string it is a NotNull. It makes no message, so it also works on a
    // failing constant at compile time.
    static constexpr void for_each_violation(argument v, auto&& visit) { visit_rules<>(v, visit); }
    template <detail::raw_input<T> U>
    static constexpr void for_each_violation(U u, auto&& visit) { visit_rules_of(+u, visit); }
    template <detail::number_holder<T> U>
    static constexpr void for_each_violation(const U& u, auto&& visit) { visit_rules_of(+u, visit); }
    template <detail::other_value<T> U>
    static constexpr void for_each_violation(const U& u, auto&& visit) { visit_rules<>(copied(u), visit); }
    template <RuleFor<T>... Proven>
    static constexpr void for_each_violation(const Validated<T, Proven...>& other, auto&& visit) {
        visit_rules<Proven...>(other.get(), visit);
    }

    // The same for a number as text. If the text is not a number, `rule` is a ReadsAs<T>.
    // If T cannot hold the number, it is a FitsIn<T>, or a ReadsAs<T> for a floating-point T.
    // This is one template for all text: with one function for a std::string_view and one for
    // a const char*, Clang 21 crashes on for_each_parse_violation(5, visit).
    template <detail::number_text U>
    static constexpr void for_each_parse_violation(const U& text, auto&& visit) requires detail::parsable<T> {
        for_each_parse_violation<10>(text, visit);
    }
    template <int Base, detail::number_text U>
    static constexpr void for_each_parse_violation(const U& text, auto&& visit) requires detail::parsable<T, Base> {
        const auto characters = detail::text_in(text);
        if constexpr (std::is_pointer_v<decltype(detail::text_in(text))>) {
            if (characters == nullptr) {
                visit(First<const char*>{});   // NotNull
                return;
            }
        }
        T v{};
        const std::errc error = detail::read_number<Base>(characters, v);
        using Number = typename detail::number_for<T>::type;
        if constexpr (std::is_integral_v<Number>) {
            if (error == std::errc::result_out_of_range) {
                visit(FitsIn<Number>{});
                return;
            }
        }
        if (error != std::errc{}) visit(ReadsAs<T, Base>{});
        else visit_rules<>(v, visit);
    }

#if defined(__cpp_lib_expected)
    // C++23: the value, or the reason it failed. The same checks and the same
    // text as violation(). The parentheses are for code with a macro `check`, such
    // as Unreal Engine. That code calls (Quantity::check)(v).
    [[nodiscard]] static constexpr std::expected<Validated, std::string> (check)(T v VETTED_LIFETIMEBOUND) {
        return check_value<hides<T>>(std::move(v));
    }

    template <detail::raw_input<T> U>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> (check)(U u) {
        return check_raw<hides<U>>(+u);
    }
    template <detail::number_holder<T> U>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> (check)(const U& u) {
        return check_raw<hides<U>>(+u);
    }
    template <detail::other_value<T> U>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> (check)(const U& u) {
        return check_value<hides<U>>(copied(u));
    }

    template <RuleFor<T>... Proven>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> (check)(Validated<T, Proven...> other) {
        if (auto reason = violation(other)) return std::unexpected(std::move(*reason));
        return Validated{std::move(other.value_), already_checked{}};
    }

    // The same for a number as text: the value, or the text of parse_violation().
    [[nodiscard]] static constexpr std::expected<Validated, std::string> parse_check(std::string_view text)
        requires detail::parsable<T>
    {
        return parse_check<10>(text);
    }
    [[nodiscard]] static constexpr std::expected<Validated, std::string> parse_check(const char* text)
        requires detail::parsable<T>
    {
        return parse_check<10>(text);
    }
    template <detail::validated_text U>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> parse_check(const U& text)
        requires detail::parsable<T>
    {
        return parse_check<10>(text);
    }
    template <int Base, detail::number_text U>
    [[nodiscard]] static constexpr std::expected<Validated, std::string> parse_check(const U& text)
        requires detail::parsable<T, Base>
    {
        T v{};
        if (auto reason = parse_failure<Base>(text, v)) return std::unexpected(std::move(*reason));
        return Validated{v, already_checked{}};
    }
#endif

    // This type with more rules. Quantity::With<AtMost<5>> is
    // Validated<int16_t, Positive, AtMost<1000>, AtMost<5>>.
    template <RuleFor<T>... More>
    using With = Validated<T, Rules..., More...>;

    // Widening: the other type's rules include all of ours, so there is
    // nothing to check. Implicit, so the narrower type is accepted wherever
    // the wider one is. Takes the other value by value, so an rvalue is moved.
    // A pointer also converts to a pointer to const or to a base class, if the
    // rules of this type are only NotNull, Secret and Tag, or a Named with one of them.
    template <typename From, RuleFor<From>... Proven>
        requires (widens<From, Proven...>)
    constexpr Validated(Validated<From, Proven...> other) : value_(std::move(other.value_)) {}

    // The same from a std::string to a std::string_view, or to the view of another string. It
    // refers to the string in `other`, so it takes a reference, and `other` must live longer.
    template <typename From, RuleFor<From>... Proven>
        requires (detail::is_string<From> && std::is_same_v<T, typename detail::view_of<From>::type> && proves<From, Proven...>)
    constexpr Validated(const Validated<From, Proven...>& other VETTED_LIFETIMEBOUND) : value_(other.get()) {}

    // Narrowing: the other type lacks some of our rules, or it is a secret and
    // this type is not. Explicit, like the constructor from a raw T, and runs
    // only the rules it lacks.
    template <RuleFor<T>... Proven>
        requires (!widens<T, Proven...>)
    constexpr explicit Validated(Validated<T, Proven...> other)
        : value_(checked_beyond<Proven...>(std::move(other.value_))) {}

    // Non-throwing narrowing. Runs only the rules the other type lacks.
    template <RuleFor<T>... Proven>
    [[nodiscard]] static constexpr std::optional<Validated> try_from(Validated<T, Proven...> other) {
        const bool passed = ((one_of<Rules, Proven...> || detail::passes<Rules>(other.get())) && ...);
        if (!passed) return std::nullopt;
        return Validated{std::move(other.value_), already_checked{}};
    }

    constexpr const T& get() const VETTED_LIFETIMEBOUND { return value_; }

    // Reads back as a plain T, so arithmetic and printing work as usual.
    // Reading out is free. Only going in is guarded. A number or a pointer
    // converts by value. Any other T converts to a reference, so a string is
    // not copied, and a string_view that a function makes from its
    // `const std::string&` parameter refers to this value, not to a temporary.
    constexpr operator T() const requires std::is_scalar_v<T> { return value_; }
    constexpr operator const T&() const VETTED_LIFETIMEBOUND requires (!std::is_scalar_v<T>) { return value_; }

    // For a function that takes a std::string_view, or a std::wstring_view if T is a
    // std::wstring. The conversion above does not reach it: C++ applies one user-defined
    // conversion, not two.
    constexpr operator typename detail::view_of<T>::type() const VETTED_LIFETIMEBOUND
        requires detail::has_view<T>
    {
        return value_;
    }

    // For a T that is a struct, block->offset instead of block.get().offset.
    constexpr const T* operator->() const VETTED_LIFETIMEBOUND requires (!not_null || !detail::has_arrow<T>) { return &value_; }

    // With the rule NotNull, also in a Named, T is a pointer that is safe to read through. So ->
    // and * reach the object that it points to, for a smart pointer too:
    // user->name, not user.get()->name.
    constexpr auto operator->() const requires (not_null && detail::has_arrow<T>) {
        if constexpr (std::is_pointer_v<T>) return value_;
        else return value_.operator->();
    }
    constexpr decltype(auto) operator*() const requires (not_null && requires(const T& p) { *p; }) { return *value_; }

    // A container reads like its T: `for (int score : scores)`, scores[0] and
    // scores.size(). These are the functions that the standard library calls for
    // any container. For the others, use ->: name->substr(0, 3). All of them are
    // const, because a change to an element can break a rule. So a std::span<int>
    // has only size() and empty(), and a std::span<const int> has all of them. A
    // type with the rule Secret has none. std::format prints everything that has a
    // begin and an end.
    constexpr auto begin() const
        requires (open_class && requires(const T& c) { *c.begin(); requires !detail::writable<decltype(*c.begin())>; })
    {
        return value_.begin();
    }
    constexpr auto end() const
        requires (open_class && requires(const T& c) { c.end(); requires !detail::writable<decltype(*c.begin())>; })
    {
        return value_.end();
    }
    constexpr auto size() const requires (open_class && requires(const T& c) { c.size(); }) { return value_.size(); }
    constexpr auto data() const
        requires (open_class && requires(const T& c) { *c.data(); requires !detail::writable<decltype(*c.data())>; })
    {
        return value_.data();
    }
    constexpr bool empty() const requires (open_class && requires(const T& c) { c.empty(); }) { return value_.empty(); }
    constexpr decltype(auto) operator[](std::size_t i) const
        requires (open_class && requires(const T& c) {
            c.size();   // not a std::shared_ptr
            requires !detail::writable<decltype(c[i])>;
        })
    {
        return value_[i];
    }

    // Moves the value out: std::move(owner).take(). For a T that cannot be
    // copied, such as a std::unique_ptr. This object is moved-from after it.
    constexpr T take() && { return std::move(value_); }

    // Prints as a plain T. The conversion above is not enough, because the
    // stream operator for std::string_view (and many other types) is a template,
    // and templates do not see through user conversions. Only <iosfwd> is
    // needed. The body is resolved at the call site, and the caller has the
    // stream header.
    template <typename C, typename Tr>
    friend std::basic_ostream<C, Tr>& operator<<(std::basic_ostream<C, Tr>& os, const Validated& v)
        requires (!hides<T> && requires { os << v.value_; })
    {
        return os << v.value_;
    }

    // A type with the rule Secret does not print by accident. Print get().
    template <typename C, typename Tr>
    friend std::basic_ostream<C, Tr>& operator<<(std::basic_ostream<C, Tr>& os, const Validated& v)
        requires (hides<T>) = delete;

    // GoogleTest calls this to print a value when a test fails. Without it,
    // GoogleTest finds the conversion to T, and prints the secret.
    friend void PrintTo(const Validated&, std::ostream* os) requires (hides<T>) { detail::print_secret(*os); }
};

// The same for a struct that inherits from a type with the rule Secret.
template <typename V>
    requires detail::has_secret<V>
void PrintTo(const V&, std::ostream* os) { detail::print_secret(*os); }

// Comparisons for a T that is a class, such as std::string. A number compares
// through its conversion to T. The operators of std::string are templates, and
// templates do not see through a conversion. So these compare the values: a
// Validated with another Validated, or with anything that T compares with. They
// make a validated string work in std::sort and std::map.

namespace detail {

// A std::optional or a std::expected compares with a value through a template of
// its own. With one here too, `name == Name::try_from(text)` is ambiguous.
template <typename U>
constexpr bool compares_with_a_value = false;
template <typename U>
constexpr bool compares_with_a_value<std::optional<U>> = true;
#if defined(__cpp_lib_expected)
template <typename U, typename E>
constexpr bool compares_with_a_value<std::expected<U, E>> = true;
#endif

// A type that a Validated<T, ...> compares with through its T. If T is itself a
// std::optional, that is T alone. With more, `optional == validated` compiles
// and compares the wrong things. Not a struct that inherits from a Validated: it
// compares as the Validated, and two ways to compare are ambiguous.
template <typename T, RuleFor<T>... Rules>
void takes_any_validated(const Validated<T, Rules...>&);
template <typename U>
concept inherits_validated = requires(const U& u) { detail::takes_any_validated(u); };   // also true for a Validated
template <typename U, typename T>
concept other_operand =
    !inherits_validated<U> && (std::same_as<U, T> || (!compares_with_a_value<U> && !compares_with_a_value<T>));

// Puts two values in order as std::pair does: with <=> if they have it, and
// with < if they do not. Many classes from before C++20 have only <.
template <typename A, typename B>
concept has_three_way = requires(const A& a, const B& b) { a <=> b; };
template <typename A, typename B>
concept has_less = requires(const A& a, const B& b) {
    { a < b } -> std::convertible_to<bool>;
    { b < a } -> std::convertible_to<bool>;
};

template <typename A, typename B>
constexpr auto order(const A& a, const B& b) {
    if constexpr (has_three_way<A, B>) return a <=> b;
    else return a < b ? std::weak_ordering::less : b < a ? std::weak_ordering::greater : std::weak_ordering::equivalent;
}

}  // namespace detail

template <typename T, typename... A, typename U, typename... B>
    requires (std::is_class_v<T> && (std::same_as<T, U> || detail::other_operand<U, T>) &&
              requires(const T& v, const U& u) { { v == u } -> std::convertible_to<bool>; })
constexpr bool operator==(const Validated<T, A...>& a, const Validated<U, B...>& b) {
    return a.get() == b.get();
}

template <typename T, typename... A, typename U>
    requires (std::is_class_v<T> && detail::other_operand<U, T> &&
              requires(const T& v, const U& u) { { v == u } -> std::convertible_to<bool>; })
constexpr bool operator==(const Validated<T, A...>& a, const U& b) {
    return a.get() == b;
}

template <typename T, typename... A, typename U, typename... B>
    requires (std::is_class_v<T> && (std::same_as<T, U> || detail::other_operand<U, T>) &&
              (detail::has_three_way<T, U> || detail::has_less<T, U>))
constexpr auto operator<=>(const Validated<T, A...>& a, const Validated<U, B...>& b) {
    return detail::order(a.get(), b.get());
}

template <typename T, typename... A, typename U>
    requires (std::is_class_v<T> && detail::other_operand<U, T> && (detail::has_three_way<T, U> || detail::has_less<T, U>))
constexpr auto operator<=>(const Validated<T, A...>& a, const U& b) {
    return detail::order(a.get(), b);
}

// Joins text: name + "!" is a std::string, as for a std::string. Not for a type
// with the rule Secret, because the result does not have the rule.

namespace detail {

template <typename V>
constexpr bool joins = false;
template <any_text T, RuleFor<T>... Rules>
constexpr bool joins<Validated<T, Rules...>> = !has_secret<Validated<T, Rules...>>;

}  // namespace detail

template <typename T, typename... A, typename U>
    requires (detail::joins<Validated<T, A...>> && !detail::inherits_validated<std::remove_cvref_t<U>> &&
              requires(const T& v, U&& u) { v + std::forward<U>(u); })
constexpr auto operator+(const Validated<T, A...>& a, U&& b) {
    return a.get() + std::forward<U>(b);
}

template <typename T, typename... A, typename U>
    requires (detail::joins<Validated<T, A...>> && !detail::inherits_validated<std::remove_cvref_t<U>> &&
              requires(const T& v, U&& u) { std::forward<U>(u) + v; })
constexpr auto operator+(U&& a, const Validated<T, A...>& b) {
    return std::forward<U>(a) + b.get();
}

template <typename T, typename... A, typename... B>
    requires (detail::joins<Validated<T, A...>> && detail::joins<Validated<T, B...>> &&
              requires(const T& v) { v + v; })
constexpr auto operator+(const Validated<T, A...>& a, const Validated<T, B...>& b) {
    return a.get() + b.get();
}

// ============================================================================
// The toolbox
// ============================================================================
//
// A rule is any struct with `passes` and `requirement`.
// `requirement` returns the bare condition ("a power of two", "<= 1000").
// Validated adds "expected" when it builds the error message, so combinators
// can nest without repeated wording.
//
// A rule with a parameter gives it as a static constexpr member, so code can
// read it: AtLeast<N>::min, AtMost<N>::max, In<...>::values, and so on. See
// docs/rules.md for the full list. The rules against a variable have no
// constexpr value, so they give no member.
//
// There are four kinds:
//   - rules about the value       (Positive, AtMost<N>, In<a, b, c>, ...)
//     their template parameters, if any, are VALUES
//   - rules built from other rules (AllOf<...>, AnyOf<...>, Not<...>, Named<...>)
//     their template parameters are RULE TYPES
//   - rules about containers      (NonEmpty, SizeAtMost<N>, Each<R>, Sorted, ...)
//     for any T with a size that you can iterate: strings, vectors, arrays, spans
//   - rules about text            (StartsWith<"...">, IpAddress, Url, ...)
//     for any T that converts to std::string_view
// plus Satisfies<function, "text"> for a one-off rule that does not deserve a struct.

// fixed_string exists only so that a string literal can be a template parameter.
template <std::size_t N>
struct fixed_string {
    char data[N]{};
    constexpr fixed_string(const char (&s)[N]) {
        for (std::size_t i = 0; i < N; ++i) data[i] = s[i];
    }
#if defined(__cpp_char8_t)
    constexpr fixed_string(const char8_t (&s)[N]) {
        for (std::size_t i = 0; i < N; ++i) data[i] = std::bit_cast<char>(s[i]);
    }
#endif
    constexpr std::string_view view() const { return {data, N - 1}; }  // without the NUL
};

// ---------------------------------------------------------------------------
// Rules about the value
// ---------------------------------------------------------------------------

namespace detail {

// Comparisons for a value against the parameter of a rule. The two can have
// different types, and the built-in operators convert a signed operand to
// unsigned: -1 >= sizeof(int) is true. So integers compare by value here, as
// std::cmp_less does. The unary plus makes an int of a char or a bool, which
// std::cmp_less does not take, and reads the number in a Validated<int> or an
// unscoped enum.
//
// The parameter 0.8 is a double, and a float cannot hold it: 0.8f is a little
// more. So AtMost<0.8> would reject 0.8f. Two floating-point numbers compare
// after `b` is rounded to the type of `a`.
//
// An integer and a floating-point number compare by value too. The operators round
// the integer first, so 2147483648.0f <= 2147483647 is true.
//
// A Validated<double> in a list compares as a double. Everything else compares as
// the operator does.
template <typename A, typename B>
concept integers = requires(const A& a, const B& b) {
    requires std::integral<decltype(+a)> && std::integral<decltype(+b)>;
};
template <typename V>
constexpr const V& bare(const V& v) { return v; }
template <typename T, RuleFor<T>... Rules>
constexpr const T& bare(const Validated<T, Rules...>& v) { return v.get(); }
template <typename V>
using bare_type = typename held<std::remove_cvref_t<V>>::type;
template <typename A, typename B>
concept floats = std::is_arithmetic_v<bare_type<A>> && std::is_arithmetic_v<bare_type<B>> &&
                 (std::floating_point<bare_type<A>> || std::floating_point<bare_type<B>>);

// Two numbers of one type that compare as the values that they stand for.
template <std::floating_point F>
struct numbers {
    F a, b;
    constexpr numbers reversed() const { return {b, a}; }
};

// b is rounded to an A if that is the smaller type. A bound that is too large for A
// stays as it is. That cast is undefined behavior.
template <std::floating_point A, std::floating_point B>
constexpr numbers<std::common_type_t<A, B>> comparable(A a, B b) {
    using F = std::common_type_t<A, B>;
    constexpr F most = static_cast<F>((std::numeric_limits<A>::max)());
    if (static_cast<F>(b) >= -most && static_cast<F>(b) <= most) return {static_cast<F>(a), static_cast<F>(static_cast<A>(b))};
    return {static_cast<F>(a), static_cast<F>(b)};
}
template <std::integral I, std::floating_point F>
constexpr numbers<F> comparable(I i, F f) {
    if constexpr (std::numeric_limits<I>::digits > std::numeric_limits<F>::digits) {
        constexpr I exact = I{1} << std::numeric_limits<F>::digits;   // an F holds each integer up to this one
        bool in_range = i <= exact;
        if constexpr (std::is_signed_v<I>) in_range = in_range && i >= -exact;
        if (!in_range) {
            // Compare with the whole part of f, as an integer. `end` is one more than
            // the largest I. It is a power of two, so it is exact.
            using D = std::common_type_t<F, double>;
            constexpr D first = static_cast<D>((std::numeric_limits<I>::min)());
            constexpr D end   = static_cast<D>((std::numeric_limits<I>::max)() / 2 + 1) * 2;
            const D d = static_cast<D>(f);
            if (!(d >= first && d < end)) return {0, f};   // f is outside of the range of I, or NaN
            const I whole = static_cast<I>(f);
            // f is so large here that it has no other part if the two are equal.
            return {static_cast<F>((i > whole) - (i < whole)), 0};
        }
    }
    return {static_cast<F>(i), f};
}
template <std::floating_point F, std::integral I>
constexpr numbers<F> comparable(F f, I i) { return comparable(i, f).reversed(); }

template <typename A, typename B>
constexpr bool equal(const A& a, const B& b) {
    if constexpr (integers<A, B>) return std::cmp_equal(+a, +b);
    else if constexpr (floats<A, B>) {
        const auto n = comparable(bare(a), bare(b));
        return n.a == n.b;
    } else return a == b;
}
template <typename A, typename B>
constexpr bool less_than(const A& a, const B& b) {
    if constexpr (integers<A, B>) return std::cmp_less(+a, +b);
    else if constexpr (floats<A, B>) {
        const auto n = comparable(bare(a), bare(b));
        return n.a < n.b;
    } else return a < b;
}
template <typename A, typename B>
constexpr bool greater_than(const A& a, const B& b) {
    if constexpr (integers<A, B>) return std::cmp_greater(+a, +b);
    else if constexpr (floats<A, B>) {
        const auto n = comparable(bare(a), bare(b));
        return n.a > n.b;
    } else return a > b;
}
template <typename A, typename B>
constexpr bool at_most(const A& a, const B& b) {
    if constexpr (integers<A, B>) return std::cmp_less_equal(+a, +b);
    else if constexpr (floats<A, B>) {
        const auto n = comparable(bare(a), bare(b));
        return n.a <= n.b;
    } else return a <= b;
}
template <typename A, typename B>
constexpr bool at_least(const A& a, const B& b) {
    if constexpr (integers<A, B>) return std::cmp_greater_equal(+a, +b);
    else if constexpr (floats<A, B>) {
        const auto n = comparable(bare(a), bare(b));
        return n.a >= n.b;
    } else return a >= b;
}

// A C string and a list of `const char*`. The == of C++ compares the addresses, so a name from
// outside is never in the list. Only In and InVar use this. For the other rules, a `const char*`
// can be a position in a buffer with no '\0' at its end. And a list of `char*` or of arrays can
// be a list of buffers.
template <typename V, typename N>
concept names = std::is_pointer_v<bare_type<V>> && std::is_pointer_v<bare_type<N>> && std::is_const_v<std::remove_pointer_t<bare_type<N>>> &&
                is_character<std::remove_const_t<std::remove_pointer_t<bare_type<N>>>> &&
                std::is_same_v<const std::remove_pointer_t<bare_type<V>>, std::remove_pointer_t<bare_type<N>>>;
template <typename C>
constexpr bool same_name(const C* a, const C* b) {
    if (a == b) return true;
    if (a == nullptr || b == nullptr) return false;
    for (; *a == *b; ++a, void(++b)) {
        if (*a == C{}) return true;
    }
    return false;
}

// True if v is equal to an element of a list.
template <typename V, typename N>
constexpr bool is_entry(const V& v, const N& element) {
    if constexpr (names<V, N>) return detail::same_name(bare(v), bare(element));
    else return detail::equal(v, element);
}

// What a rule needs from a type. With these, a rule that does not fit T is an
// error at the `using` line: Validated<std::string, Positive>. Each is true for an
// `unknown` type. The V is not const, because the rules take a copy.
template <typename V, typename... N>
concept has_equal = unknown<V, N...> || requires(V& v, const N&... n) { (void(v == n), ...); };
template <typename V>
concept has_zero = std::is_pointer_v<V> || has_equal<V, int>;
template <typename V, typename N>
concept has_less_than = unknown<V, N> || requires(V& v, const N& n) { v < n; };
template <typename V, typename N>
concept has_greater_than = unknown<V, N> || requires(V& v, const N& n) { v > n; };
template <typename V, typename N>
concept has_at_most = unknown<V, N> || requires(V& v, const N& n) { v <= n; };
template <typename V, typename N>
concept has_at_least = unknown<V, N> || requires(V& v, const N& n) { v >= n; };
template <typename V, typename N>
concept has_remainder = unknown<V, N> || requires(V& v, const N& n) { v % n == 0; };
template <typename V, typename N>
concept has_bits = unknown<V, N> || requires(V& v, const N& n) { v & n; };
// Not text such as a std::string_view: in C++20, `v != nullptr` makes one from the nullptr, and
// reads through it. A const char*, and a class that compares itself with nullptr, are fine.
template <typename V>
concept has_null = unknown<V> || (!any_text<bare_type<V>> && requires(V& v) { v != nullptr; });
template <typename V>
concept has_difference = unknown<V> || requires(V& v) { v - v == 0; };
template <typename C>
concept has_size = unknown<C> || requires(const C& c) { std::size(c); };
template <typename C>
concept has_elements = unknown<C> || requires(const C& c) { std::begin(c); std::end(c); };
template <typename C>
concept has_bytes = requires(const C& c) {
    static_cast<unsigned char>(*std::begin(c));
    requires sizeof(*std::begin(c)) == 1 && !std::is_same_v<std::remove_cvref_t<decltype(*std::begin(c))>, bool>;
};
template <typename C>
concept text_or_bytes = unknown<C> || has_bytes<C> || std::is_convertible_v<const C&, std::string_view> || char8_text<C>;
template <typename V>
concept bare_number = number<bare_type<V>>;
template <typename V>
concept bit_field = std::integral<bare_type<V>> && sizeof(bare_type<V>) <= sizeof(unsigned long long);

// |n|, as the unsigned type of the same size. The smallest int has no
// positive int, so the subtraction is unsigned.
constexpr auto magnitude(std::integral auto n) {
    using U = std::make_unsigned_t<decltype(n)>;
    return n < 0 ? U{} - static_cast<U>(n) : static_cast<U>(n);
}

// v % n == 0. If only one of them is signed, -5 % 5u is not 0, so this
// divides the magnitudes.
template <typename V, typename N>
constexpr bool multiple_of(const V& v, const N& n) {
    if constexpr (integers<V, N>) {
        if constexpr (std::is_signed_v<decltype(+v)> != std::is_signed_v<decltype(+n)>) {
            return magnitude(+v) % magnitude(+n) == 0;
        } else {
            // Every integer is a multiple of -1. The division would overflow
            // for the smallest one, and stop the program.
            if constexpr (std::is_signed_v<decltype(+n)>) {
                if (+n == -1) return true;
            }
            return v % n == 0;
        }
    } else {
        return v % n == 0;
    }
}

// n in the type of a & b. The operators convert an integer to it by themselves, and
// the compiler can warn about the sign. Any other type stays as it is.
template <typename A, typename B, typename N>
constexpr decltype(auto) as_bits(const N& n) {
    if constexpr (integers<A, B>) return static_cast<decltype(+std::declval<const A&>() & +std::declval<const B&>())>(n);
    else return (n);
}

// True if v has no bits outside mask. The cast widens mask before the ~. In
// ~0xFFu the high bits of a uint64_t are 0, so `v & ~mask` does not see them. The
// {} is 0, also for an enum class with operators of its own.
template <typename V, typename M>
constexpr bool only_bits(const V& v, const M& mask) {
    using Bits = std::remove_cvref_t<decltype(as_bits<V, M>(v) & as_bits<V, M>(mask))>;
    return (as_bits<V, M>(v) & ~static_cast<Bits>(mask)) == Bits{};
}
template <typename V, typename M>
constexpr bool all_bits(const V& v, const M& mask) {
    return (as_bits<V, M>(v) & as_bits<V, M>(mask)) == as_bits<V, M>(mask);
}

}  // namespace detail

struct Positive {
    static constexpr bool passes(detail::has_greater_than<int> auto v) { return v > 0; }
    static std::string requirement() { return "> 0"; }
};

// Zero or more. Positive, NonZero and NonNegative are the three sign checks.
struct NonNegative {
    static constexpr bool passes(detail::has_at_least<int> auto v) { return v >= 0; }
    static std::string requirement() { return ">= 0"; }
};

template <auto Min>
struct AtLeast {
    static constexpr auto min = Min;
    static constexpr bool passes(detail::has_at_least<decltype(Min)> auto v) { return detail::at_least(v, Min); }
    static std::string requirement() { return ">= " + detail::to_text(Min); }
};

template <auto Max>
struct AtMost {
    static constexpr auto max = Max;
    static constexpr bool passes(detail::has_at_most<decltype(Max)> auto v) { return detail::at_most(v, Max); }
    static std::string requirement() { return "<= " + detail::to_text(Max); }
};

struct PowerOfTwo {
    static constexpr bool passes(detail::has_bits<int> auto v) { return v > 0 && (v & (v - 1)) == 0; }
    static std::string requirement() { return "a power of two"; }
};

template <auto N>
struct LessThan {
    static constexpr auto bound = N;
    static constexpr bool passes(detail::has_less_than<decltype(N)> auto v) { return detail::less_than(v, N); }
    static std::string requirement() { return "< " + detail::to_text(N); }
};

template <auto N>
struct GreaterThan {
    static constexpr auto bound = N;
    static constexpr bool passes(detail::has_greater_than<decltype(N)> auto v) { return detail::greater_than(v, N); }
    static std::string requirement() { return "> " + detail::to_text(N); }
};

// Unlike Positive, this allows negative values. Use it for divisors and
// strides, where -1 is valid and 0 is not.
struct NonZero {
    static constexpr bool passes(detail::has_zero auto v) { return v != 0; }
    static std::string requirement() { return "non-zero"; }
};

struct Even {
    static constexpr bool passes(detail::has_remainder<int> auto v) { return v % 2 == 0; }
    static std::string requirement() { return "even"; }
};

struct Odd {
    static constexpr bool passes(detail::has_remainder<int> auto v) { return v % 2 != 0; }
    static std::string requirement() { return "odd"; }
};

// For raw pointers and smart pointers. Put it first, so the rules
// after it never read through a null pointer.
struct NotNull {
    static constexpr bool passes(const detail::has_null auto& p) {
        static_assert(!requires { typename std::remove_cvref_t<decltype(p)>::value_type; p.has_value(); p.value() != nullptr; },
                      "NotNull does not fit a std::optional or a std::expected, because an empty one is not null. "
                      "Use a std::optional of a Validated");
        return p != nullptr;
    }
    static std::string requirement() { return "not null"; }
};

template <auto N>
struct MultipleOf {
    static_assert(N != 0, "MultipleOf<0> divides by zero");
    static constexpr auto divisor = N;
    static constexpr bool passes(detail::has_remainder<decltype(N)> auto v) { return detail::multiple_of(v, N); }
    static std::string requirement() { return "a multiple of " + detail::to_text(N); }
};

// The same check as MultipleOf, named for sizes and addresses.
template <auto N>
using Aligned = MultipleOf<N>;

// Passes if the value is representable in an N-bit unsigned field.
template <std::size_t N>
struct FitsInBits {
    static constexpr std::size_t bits = N;
    static constexpr bool passes(detail::bit_field auto value) {
        const auto v = detail::bare(value);
        if constexpr (N >= std::numeric_limits<unsigned long long>::digits) {
            // The upper bound 2^N is wider than `unsigned long long`, so every
            // non-negative value fits. Only the sign check matters. A shift by
            // this width is undefined behavior, so this branch does not
            // instantiate it (this also silences -Wshift-count-overflow).
            return v >= 0;
        } else {
            return v >= 0 && static_cast<unsigned long long>(v) < (1ULL << N);
        }
    }
    static std::string requirement() { return "representable in " + detail::to_text(N) + " bits"; }
};

// Passes if the value is representable in the integer type U, so a narrowing
// cast to U is safe. The signed counterpart of FitsInBits. FitsInBits<8> is
// 0..255, FitsIn<int8_t> is -128..127. A floating-point value passes if it is a
// whole number in range. Validated runs this rule on a number that is not a T.
template <std::integral U>
struct FitsIn {
    static constexpr bool passes(detail::bare_number auto v) { return detail::representable<U>(detail::bare(v)); }
    static std::string requirement() {
        if (std::is_same_v<U, bool>) return "0 or 1";
        return std::string("representable in ") + (std::is_signed_v<U> ? "a signed " : "an unsigned ") +
               std::to_string(std::numeric_limits<U>::digits + std::is_signed_v<U>) + "-bit integer";
    }
};

// Passes if the value sets no bits outside Mask. For flag words and permission bits.
template <auto Mask>
struct OnlyBits {
    static constexpr auto mask = Mask;
    static constexpr bool passes(detail::has_bits<decltype(Mask)> auto v) { return detail::only_bits(v, Mask); }
    static std::string requirement() { return "within bit mask " + detail::to_text(Mask); }
};

// Passes if every bit in Mask is set. The counterpart of OnlyBits. OnlyBits
// says which bits may be set. HasBits says which bits must be set.
template <auto Mask>
struct HasBits {
    static constexpr auto mask = Mask;
    static constexpr bool passes(detail::has_bits<decltype(Mask)> auto v) { return detail::all_bits(v, Mask); }
    static std::string requirement() { return "with bit mask " + detail::to_text(Mask) + " set"; }
};

// Rejects NaN and infinity. NaN compares false with everything, so Between
// alone rejects NaN with a misleading message. Put Finite first.
// (v == v fails only for NaN. v - v == 0 fails only for infinity.)
//
// With -ffast-math the compiler assumes that there is no NaN and no infinity, and
// removes this check. Each other way to test for them goes the same way. So the
// build stops there.
struct Finite {
    static constexpr bool passes(detail::has_difference auto v) {
#if (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__) || defined(_M_FP_FAST)
        static_assert(!std::is_floating_point_v<detail::bare_type<decltype(v)>>,
                      "the compiler removes the rule Finite with -ffast-math: add -fno-finite-math-only after it. "
                      "With /fp:fast of MSVC: use /fp:precise");
#endif
        return v == v && v - v == 0;
    }
    static std::string requirement() { return "finite"; }
};

namespace detail {

// A `const wchar_t*`, or an array of it. And the same for a char16_t and a char32_t.
template <typename N>
concept wide_name = std::is_pointer_v<std::decay_t<N>> && std::is_const_v<std::remove_pointer_t<std::decay_t<N>>> &&
                    is_character<std::remove_const_t<std::remove_pointer_t<std::decay_t<N>>>> && sizeof(std::remove_pointer_t<std::decay_t<N>>) > 1;

// An element of a list, for the message. In and InVar read such a name as text. The other rules
// do not, because there it can be a position in a buffer. So to_text does not print it.
template <typename N>
std::string entry_text(const N& element) {
    if constexpr (wide_name<const N>) {
        using View = std::basic_string_view<std::remove_const_t<std::remove_pointer_t<std::decay_t<const N>>>>;
        if constexpr (std::is_array_v<N>) {   // it can have no '\0' at its end
            const View all(element, std::extent_v<N>);
            return detail::quoted_wide(all.substr(0, all.find(typename View::value_type{})));
        } else {
            return element == nullptr ? "null" : detail::quoted_wide(View(element));
        }
    } else {
        return to_text(element);
    }
}

}  // namespace detail

// Passes if the value is in the given set. Template parameters are values,
// all of one type. `values` holds them in a std::array. It is maybe_unused,
// because GCC 11 and 12 warn about it for an enum in an unnamed namespace.
template <auto... Allowed>
struct In {
    [[maybe_unused]] static constexpr std::array values{Allowed...};
    static constexpr bool passes(detail::has_equal<decltype(Allowed)...> auto v) { return (detail::is_entry(v, Allowed) || ...); }
    static std::string requirement() {
        std::string s = "one of {";
        ((s += detail::entry_text(Allowed) + " "), ...);
        s.back() = '}';
        return s;
    }
};

// ---------------------------------------------------------------------------
// Rules built from other rules
// ---------------------------------------------------------------------------

namespace detail {

// False for Between<100, 0> and SizeBetween<10, 5>, because no value passes. Two
// limits that do not compare at compile time are true.
template <typename... Rules>
constexpr bool in_order = true;
template <auto Lo, auto Hi>
    requires (integers<decltype(Lo), decltype(Hi)> || requires { typename std::bool_constant<(Lo <= Hi)>; })
constexpr bool in_order<AtLeast<Lo>, AtMost<Hi>> = at_most(Lo, Hi);

}  // namespace detail

template <typename... Rules>
struct AllOf;
template <typename... Rules>
struct AnyOf;

namespace detail {

// False for a rule that has no definition yet. A variable and not a concept, because
// GCC stops when the result of a concept changes later in the file. It does not use
// sizeof(Rule): with that, GCC 16 warns at the definition. It looks for the copy assignment
// first, because a function of the rule that returns `auto` can need a type that comes later.
// A rule with a const member has no copy assignment. For that one, it looks for `passes`.
template <typename Rule>
constexpr bool is_defined = requires { &Rule::passes; };
template <typename Rule>
    requires requires { static_cast<Rule& (Rule::*)(const Rule&)>(&Rule::operator=); }
constexpr bool is_defined<Rule> = true;

// True if every rule takes a V. The rules use it as `const fits<Rule> auto& v`,
// because GCC 11 and 12 can crash on a `requires fits<decltype(v), Rule>`.
template <typename Rule, typename V>
concept takes_value = !is_defined<Rule> || (!cuts<Rule, V> && requires(const V& v) { Rule::passes(v); });
template <typename V, typename... Rules>
concept fits = unknown<V> || (takes_value<Rules, V> && ...);

// False if a rule inside another rule gets only a part of a V. The `using` line did not test
// that for an `unknown` V, or if the rule had no definition there.
template <typename V, typename... Rules>
constexpr bool gets_whole = (!cuts<Rules, std::remove_cvref_t<V>> && ...);

// False if the only rule inside another rule gives something that is a bool only in a
// condition, such as a std::error_code. With two rules, `&&` and `||` make one.
template <typename V, typename... Rules>
constexpr bool gives_bool = sizeof...(Rules) != 1 || (std::is_convertible_v<decltype(Rules::passes(std::declval<V>())), bool> && ...);

// The same for the function or the lambda of a Satisfies. Always true for a lambda with
// an `auto` parameter: a test would compile its body here, and the body can need a type
// that is defined later in the file. A pointer to a member must be one of V, or one of the
// object that a V points to. Another class can inherit it, and its definition can come later.
template <typename Class, typename Member>
std::type_identity<Class> class_of(Member Class::*);
template <typename V, auto Predicate>
concept can_inherit =
    unknown<V> && !std::is_same_v<std::remove_cv_t<std::remove_pointer_t<V>>, typename decltype(detail::class_of(Predicate))::type>;
template <typename V, auto Predicate>
concept fits_predicate =
    (!std::is_member_pointer_v<decltype(Predicate)> || can_inherit<V, Predicate> ||
     std::is_invocable_r_v<bool, decltype(Predicate), const typename held<V>::type&>) &&
    !requires { requires !decltype(detail::takes<V>(Predicate))::value; } &&
    !requires { requires !decltype(detail::takes<V>(std::declval<decltype(&std::remove_cv_t<decltype(Predicate)>::operator())>()))::value; };

// The word that joins the parts of a rule in its message.
enum class joined_by { nothing, and_, or_ };
template <typename Rule>
constexpr joined_by joiner = joined_by::nothing;
template <typename... Rules>
constexpr joined_by joiner<AllOf<Rules...>> = joined_by::and_;
template <typename... Rules>
constexpr joined_by joiner<AnyOf<Rules...>> = joined_by::or_;
template <typename Rule>
constexpr joined_by joiner<AllOf<Rule>> = joiner<Rule>;
template <typename Rule>
constexpr joined_by joiner<AnyOf<Rule>> = joiner<Rule>;

// The requirement of a rule inside another one. Without the parentheses,
// Not<Between<0, 10>> says "not >= 0 and <= 10".
template <typename Rule>
std::string part(bool parentheses = joiner<Rule> != joined_by::nothing) {
    return parentheses ? "(" + requirement_of<Rule>() + ")" : requirement_of<Rule>();
}

}  // namespace detail

// Passes only if every listed rule passes. Template parameters are rule types.
template <typename... Rules>
struct AllOf {
    static_assert(detail::in_order<Rules...>,
                  "no size passes: the first limit of SizeBetween or CharactersBetween is more than the second");
    static constexpr bool passes(const detail::fits<Rules...> auto& v) {
        static_assert(detail::gets_whole<decltype(v), Rules...>, "The parameter of Rule::passes is too small for the value");
        static_assert(detail::gives_bool<decltype(v), Rules...>, "Rule::passes does not give a bool");
        return (detail::passes<Rules>(v) && ...);
    }
    static std::string requirement() {
        std::string s;
        ((s += (s.empty() ? "" : " and ") +
               detail::part<Rules>(sizeof...(Rules) > 1 && detail::joiner<Rules> == detail::joined_by::or_)), ...);
        return s;
    }
};

// Passes if at least one listed rule passes.
template <typename... Rules>
struct AnyOf {
    static constexpr bool passes(const detail::fits<Rules...> auto& v) {
        static_assert(detail::gets_whole<decltype(v), Rules...>, "The parameter of Rule::passes is too small for the value");
        static_assert(detail::gives_bool<decltype(v), Rules...>, "Rule::passes does not give a bool");
        return (detail::passes<Rules>(v) || ...);
    }
    static std::string requirement() {
        std::string s;
        ((s += (s.empty() ? "" : ", or ") + detail::requirement_of<Rules>()), ...);
        return s;
    }
};

// Passes if the wrapped rule fails.
template <typename Rule>
struct Not {
    static constexpr bool passes(const detail::fits<Rule> auto& v) {
        static_assert(detail::gets_whole<decltype(v), Rule>, "The parameter of Rule::passes is too small for the value");
        return !detail::passes<Rule>(v);
    }
    static std::string requirement() { return "not " + detail::part<Rule>(); }
};

// Keeps the check of Rule and replaces its message. A nested combinator can
// produce "a multiple of 5 and <= 50, or one of {100}". Wrap it in Named to
// say what it means.
template <typename Rule, fixed_string Description>
struct Named {
    static constexpr std::string_view description = Description.view();
    static constexpr bool passes(const detail::fits<Rule> auto& v) {
        static_assert(detail::gets_whole<decltype(v), Rule>, "The parameter of Rule::passes is too small for the value");
        static_assert(detail::gives_bool<decltype(v), Rule>, "Rule::passes does not give a bool");
        return detail::passes<Rule>(v);
    }
    static std::string requirement() { return Description.data; }
};

// Inside the namespace, because MSVC does not take `detail::is_secret<...>` from outside.
namespace detail {
template <typename Rule, fixed_string Description>
constexpr bool is_secret<Named<Rule, Description>> = is_secret<Rule>;
template <typename Rule, fixed_string Description>
constexpr bool for_any_pointer<Named<Rule, Description>> = for_any_pointer<Rule>;
template <typename Rule, fixed_string Description>
constexpr bool excludes_null<Named<Rule, Description>> = excludes_null<Rule>;
template <typename... Rules>
constexpr bool excludes_null<AllOf<Rules...>> = (excludes_null<Rules> || ...);
template <typename... Rules>
constexpr bool excludes_null<AnyOf<Rules...>> = sizeof...(Rules) != 0 && (excludes_null<Rules> && ...);
}  // namespace detail

// Passes always. The error messages of a type with this rule do not show the
// value: "value: expected of size >= 8". For passwords, tokens and keys. `<<`
// and std::format do not compile for it, and get() gives the value. A conversion
// to a type without this rule is explicit. A function that takes a std::string
// still accepts it. It hides the value and not the rules, so put a rule that
// holds a secret, such as an InVar over a list of std::string tokens, in Named.
struct Secret {
    static constexpr bool passes(const auto&) { return true; }
    static std::string requirement() { return "a secret"; }
};

// Passes always. It makes two types with the same rules different, so that a
// width cannot go where a height is expected:
//
//     using Width  = Validated<int, Positive, Tag<"width">>;
//     using Height = Validated<int, Positive, Tag<"height">>;
//
// Both convert to a Validated<int, Positive>. Height{width} is explicit, and
// compiles.
template <fixed_string Name>
struct Tag {
    static constexpr std::string_view name = Name.view();
    static constexpr bool passes(const auto&) { return true; }
    static std::string requirement() { return "tagged " + detail::quoted(Name.view()); }
};

namespace detail {

template <fixed_string Name>
constexpr bool for_any_pointer<Tag<Name>> = true;

// True for a rule that says nothing about the value.
template <typename Rule>
constexpr bool only_marks = std::is_same_v<Rule, Secret>;
template <fixed_string Name>
constexpr bool only_marks<Tag<Name>> = true;

// The requirement of a Validated type. Not the one of an AllOf<Rules...>: that does not compile
// with limits in the wrong order, and it has the Secret and the Tag too.
template <typename... Rules>
std::string type_requirement() {
    [[maybe_unused]] constexpr int count = (0 + ... + (only_marks<Rules> ? 0 : 1));
    std::string s;
    ([&] {
        if constexpr (!only_marks<Rules>) s += (s.empty() ? "" : " and ") + part<Rules>(count > 1 && joiner<Rules> == joined_by::or_);
    }(), ...);
    return s;
}

}  // namespace detail

// Named combinations, so the intent reads at the use site.
template <auto Lo, auto Hi>
using Between = AllOf<AtLeast<Lo>, AtMost<Hi>>;

template <auto... Values>
using NotIn = Not<In<Values...>>;

// Between and NotIn are aliases, so that Between<0, 100> stays the same type
// as AllOf<AtLeast<0>, AtMost<100>>. These two specializations add the
// readable values: Between<Lo, Hi>::min and ::max, NotIn<...>::values. The
// checks and the messages are the same as for the general templates.
template <auto Lo, auto Hi>
struct AllOf<AtLeast<Lo>, AtMost<Hi>> {
    static_assert(detail::in_order<AtLeast<Lo>, AtMost<Hi>>, "no value passes: the first limit of Between is more than the second");
    static constexpr auto min = Lo;
    static constexpr auto max = Hi;
    static constexpr bool passes(const detail::fits<AtLeast<Lo>, AtMost<Hi>> auto& v) {
        return AtLeast<Lo>::passes(v) && AtMost<Hi>::passes(v);
    }
    static std::string requirement() { return AtLeast<Lo>::requirement() + " and " + AtMost<Hi>::requirement(); }
};

template <auto... Values>
struct Not<In<Values...>> {
    [[maybe_unused]] static constexpr auto values = In<Values...>::values;
    static constexpr bool passes(const detail::fits<In<Values...>> auto& v) { return !In<Values...>::passes(v); }
    static std::string requirement() { return "not " + In<Values...>::requirement(); }
};

// 1..65535. Pairs with Hostname and IpAddress below.
using PortNumber = Named<Between<1, 65535>, "a port number 1..65535">;

// ---------------------------------------------------------------------------
// Rules about containers
// ---------------------------------------------------------------------------
//
// For any T that std::size, std::begin and std::end accept: std::string,
// std::string_view, std::vector, std::array, std::span, and so on.

struct NonEmpty {
    // A std::forward_list has no size(), and a std::valarray no empty().
    static constexpr bool passes(const detail::has_size auto& c) {
        if constexpr (requires { std::empty(c); }) return !std::empty(c);
        else return !detail::equal(std::size(c), 0);
    }
    static std::string requirement() { return "non-empty"; }
};

template <std::size_t N>
struct SizeIs {
    static constexpr std::size_t size = N;
    static constexpr bool passes(const detail::has_size auto& c) { return detail::equal(std::size(c), N); }
    static std::string requirement() { return "of size " + detail::to_text(N); }
};

template <std::size_t N>
struct SizeAtLeast {
    static constexpr std::size_t min = N;
    static constexpr bool passes(const detail::has_size auto& c) { return detail::at_least(std::size(c), N); }
    static std::string requirement() { return "of size >= " + detail::to_text(N); }
};

template <std::size_t N>
struct SizeAtMost {
    static constexpr std::size_t max = N;
    static constexpr bool passes(const detail::has_size auto& c) { return detail::at_most(std::size(c), N); }
    static std::string requirement() { return "of size <= " + detail::to_text(N); }
};

namespace detail {
template <std::size_t Lo, std::size_t Hi>
constexpr bool in_order<SizeAtLeast<Lo>, SizeAtMost<Hi>> = Lo <= Hi;
}  // namespace detail

template <std::size_t Lo, std::size_t Hi>
using SizeBetween = AllOf<SizeAtLeast<Lo>, SizeAtMost<Hi>>;

namespace detail {

// True if Rule takes an element.
template <typename C, typename Rule>
concept elements_fit = unknown<C> || requires(const C& c) { requires fits<std::remove_cvref_t<decltype(*std::begin(c))>, Rule>; };

}  // namespace detail

// Passes if every element passes Rule. The template parameter is a rule type,
// so the whole toolbox applies to elements. Example: Each<Between<0, 100>>.
template <typename Rule>
struct Each {
    static constexpr bool passes(const detail::elements_fit<Rule> auto& c) {
        for (const auto& element : c) {
            static_assert(detail::gets_whole<decltype(element), Rule>, "The parameter of Rule::passes is too small for the value");
            if (!detail::passes<Rule>(element)) return false;
        }
        return true;
    }
    static std::string requirement() { return "each element " + detail::part<Rule>(); }
    // "element 2: value 300: expected >= 0 and <= 100". The first element is 0.
    template <bool Hide>
    static std::string failure(const auto& c) {
        std::size_t index = 0;
        for (const auto& element : c) {
            if (!detail::passes<Rule>(element)) {
                return "element " + std::to_string(index) + ": " + detail::failure<Rule, Hide>(element);
            }
            ++index;
        }
        return "value: expected " + requirement();
    }
    // One message for each element that fails. For a long list, the first ones and
    // the count: "5000 elements fail: expected >= 0 and <= 100".
    template <bool Hide>
    static void failures(const auto& c, auto add) {
        std::size_t index = 0, failed = 0;
        for (const auto& element : c) {
            if (!detail::passes<Rule>(element) && ++failed <= detail::shown_elements) {
                detail::failures<Rule, Hide>(
                    element, [&](std::string reason) { add("element " + std::to_string(index) + ": " + std::move(reason)); });
            }
            ++index;
        }
        // None, if another thread changed the limit of a Var rule after the check.
        if (failed == 0) add("value: expected " + requirement());
        if (failed > detail::shown_elements) {
            add(std::to_string(failed) + " elements fail: expected " + detail::requirement_of<Rule>());
        }
    }
};

namespace detail {

// Both functions below give the position of an element, and not an iterator. So an iterator
// needs only a copy, a ++, a * and a != with the end, which can have another type. Sorted also
// needs an it++.
inline constexpr std::size_t no_element = static_cast<std::size_t>(-1);

// The first element that is less than the one before it. A hand-written loop,
// because <algorithm> alone would be a third of the compile time of this header.
// It reads the list one time, because a stream gives each element only once. It needs an it++,
// because after ++it, a copy of the iterator of a stream can read the next element too. What
// it++ returns still gives the element before.
constexpr std::size_t first_unsorted(const auto& c) {
    auto it = std::begin(c);
    if (!(it != std::end(c))) return no_element;
    for (std::size_t index = 1;; ++index) {
        auto previous = it++;
        if (!(it != std::end(c))) return no_element;
        if (*it < *previous) return index;
    }
}

// True for a number and for text: if a is less than b, and b than c, then a is not equal
// to c. The operators of another class can say something else.
template <typename V>
constexpr bool has_order = std::is_arithmetic_v<bare_type<V>> || is_string<bare_type<V>> || std::is_same_v<bare_type<V>, std::string_view>;

// The first element that is equal to one before it. If an element is more than all the
// ones before it, there is no need to look at them.
constexpr std::size_t first_repeated(const auto& c) {
    auto it = std::begin(c);
    if (!(it != std::end(c))) return no_element;
    [[maybe_unused]] auto most = it;
    std::size_t index = 1;
    for (++it; it != std::end(c); ++it, void(++index)) {
        if constexpr (has_order<decltype(*it)> && std::is_copy_assignable_v<decltype(it)>) {
            if (*most < *it && *it > *most) {   // both, because at compile time MSVC says that 1 < NaN
                most = it;
                continue;
            }
        }
        auto earlier = std::begin(c);
        for (std::size_t i = 0; i < index; ++i, void(++earlier)) {
            if (*earlier == *it) return index;
        }
    }
    return no_element;
}

// "element 2: value 50: expected sorted". The first element is 0.
template <typename Rule, bool Hide>
std::string element_failure(const auto& c, std::size_t index) {
    auto it = std::begin(c);
    for (std::size_t i = 0; i < index && it != std::end(c); ++i) ++it;
    // None, if another thread changed the list after the check, or if the list is a stream.
    if (index == no_element || !(it != std::end(c))) return "value: expected " + Rule::requirement();
    return "element " + std::to_string(index) + ": " + (Hide ? "value" : describe_value(*it)) + ": expected " + Rule::requirement();
}

}  // namespace detail

// Ascending, equal neighbors allowed. Add Unique for strictly ascending. NaN is not
// less than any number, so a list with one can pass: put Each<Finite> first. The
// message has the first element that is less than the one before it. It reads the list
// again, so for a stream it can name another one, or none.
struct Sorted {
    static constexpr bool passes(const detail::has_elements auto& c) { return detail::first_unsorted(c) == detail::no_element; }
    static std::string requirement() { return "sorted"; }
    template <bool Hide, std::same_as<Sorted> Rule>
    static std::string failure(const auto& c) { return detail::element_failure<Rule, Hide>(c, detail::first_unsorted(c)); }
};

// No two elements equal. Compares every pair, so it is O(n^2). That is fine
// for the lookup tables and short lists it is meant for. For a list from
// outside, put a size limit before it, such as SizeAtMost<1000>: 100,000
// elements take most of a second. A sorted list of numbers or text takes one pass.
// NaN is not equal to NaN, so two of them pass. The message has the first element
// that is equal to one before it. Not for a stream: this reads the list more than once.
struct Unique {
    static constexpr bool passes(const detail::has_elements auto& c) { return detail::first_repeated(c) == detail::no_element; }
    static std::string requirement() { return "without duplicates"; }
    template <bool Hide, std::same_as<Unique> Rule>
    static std::string failure(const auto& c) { return detail::element_failure<Rule, Hide>(c, detail::first_repeated(c)); }
};

// ---------------------------------------------------------------------------
// Rules about text
// ---------------------------------------------------------------------------
//
// For any T that converts to std::string_view: std::string, std::string_view,
// or a `const char*` (put NotNull first for that one). And for the same three of char8_t.
//
// Hostname, Ipv4Address, Ipv6Address, EmailAddress, Url, MacAddress and Uuid
// check the SHAPE of the text, at compile time when the value is a constant.
// They do not resolve names, connect to anything, or implement every corner
// of the RFCs. They accept a well-formed value and reject the rest, which is
// what a boundary check needs. Each rule states the exact shape it accepts.

namespace detail {

constexpr bool is_digit(char c) { return c >= '0' && c <= '9'; }
constexpr bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
constexpr bool is_alnum(char c) { return is_digit(c) || is_alpha(c); }
constexpr bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// One label of a hostname: 1..63 letters, digits or hyphens, and a hyphen
// is not the first or the last character.
constexpr bool is_label(std::string_view s) {
    if (s.empty() || s.size() > 63 || s.front() == '-' || s.back() == '-') return false;
    for (char c : s) {
        if (!is_alnum(c) && c != '-') return false;
    }
    return true;
}

// A number, as an old notation for an IPv4 address has it: 10, 0x7F or 0x.
constexpr bool is_number_label(std::string_view s) {
    const bool hex = s.starts_with("0x") || s.starts_with("0X");
    for (char c : s.substr(hex ? 2 : 0)) {
        if (hex ? !is_hex(c) : !is_digit(c)) return false;
    }
    return true;
}

// Labels separated by dots, at most 253 characters in all. "localhost" passes.
// The last label is not a number, because browsers and many systems read such
// text as an IPv4 address. So "192.168.1.999", "127.1" and "0x7F.1" fail.
constexpr bool is_hostname(std::string_view s) {
    if (s.empty() || s.size() > 253) return false;
    while (true) {
        const std::size_t dot = s.find('.');
        if (!is_label(s.substr(0, dot))) return false;
        if (dot == std::string_view::npos) return !is_number_label(s);
        s.remove_prefix(dot + 1);
    }
}

// Four decimal octets 0..255 separated by dots. No leading zeros, so "01.2.3.4"
// fails: some parsers read a leading zero as octal.
constexpr bool is_ipv4(std::string_view s) {
    int octets = 0;
    while (true) {
        std::size_t digits = 0;
        int value = 0;
        while (digits < s.size() && digits < 3 && is_digit(s[digits])) {
            value = value * 10 + (s[digits] - '0');
            ++digits;
        }
        if (digits == 0 || value > 255 || (digits > 1 && s[0] == '0')) return false;
        ++octets;
        s.remove_prefix(digits);
        if (s.empty()) return octets == 4;
        if (s[0] != '.' || octets == 4) return false;
        s.remove_prefix(1);
    }
}

// Eight groups of 1..4 hex digits separated by colons. One "::" may stand in
// for one or more groups of zeros. The last two groups may be written as an
// IPv4 address ("::ffff:192.0.2.1"). Zone IDs ("%eth0") are not accepted.
constexpr bool is_ipv6(std::string_view s) {
    int groups = 0;
    bool compressed = false;
    if (s.starts_with("::")) {
        compressed = true;
        s.remove_prefix(2);
    } else if (s.starts_with(':')) {
        return false;
    }
    while (!s.empty()) {
        std::size_t end = s.find(':');
        if (end == std::string_view::npos) end = s.size();
        const std::string_view group = s.substr(0, end);
        if (group.find('.') != std::string_view::npos) {
            // An embedded IPv4 address must be the last thing in the text.
            if (end != s.size() || !is_ipv4(group)) return false;
            groups += 2;
            break;
        }
        if (group.empty() || group.size() > 4) return false;
        for (char c : group) {
            if (!is_hex(c)) return false;
        }
        ++groups;
        s.remove_prefix(end);
        if (s.empty()) break;
        s.remove_prefix(1);  // the ':'
        if (s.starts_with(':')) {
            if (compressed) return false;  // a second "::"
            compressed = true;
            s.remove_prefix(1);
        } else if (s.empty()) {
            return false;  // a single trailing ':'
        }
    }
    return compressed ? groups < 8 : groups == 8;
}

// The characters RFC 5322 allows in an unquoted local part, except the dot.
// is_email handles the dot itself.
constexpr bool is_atext(char c) {
    return is_alnum(c) || std::string_view{"!#$%&'*+-/=?^_`{|}~"}.find(c) != std::string_view::npos;
}

// local@domain. The local part is 1..64 atext characters with single dots
// between them. The domain is a hostname with at least one dot. This is the
// shape of almost every real address. It rejects quoted local parts,
// comments, and IP-literal domains. RFC 5322 allows them, and almost nothing
// uses them.
constexpr bool is_email(std::string_view s) {
    const std::size_t at = s.find('@');
    if (at == std::string_view::npos || at == 0 || at > 64) return false;
    const std::string_view local = s.substr(0, at);
    const std::string_view domain = s.substr(at + 1);
    if (local.front() == '.' || local.back() == '.' || local.find("..") != std::string_view::npos) {
        return false;
    }
    for (char c : local) {
        if (c != '.' && !is_atext(c)) return false;
    }
    return domain.find('.') != std::string_view::npos && is_hostname(domain);
}

// True for "http" and "https", in any case. The scheme has only letters, digits,
// "+", "-" and ".", and `| 0x20` changes only the letters of those.
constexpr bool is_http(std::string_view scheme) {
    constexpr std::string_view https = "https";
    if (scheme.size() != 4 && scheme.size() != 5) return false;
    for (std::size_t i = 0; i < scheme.size(); ++i) {
        if ((scheme[i] | 0x20) != https[i]) return false;
    }
    return true;
}

// "//" and then a host, after an optional "user@" and before an optional port.
constexpr bool has_host(std::string_view s) {
    if (!s.starts_with("//")) return false;
    s.remove_prefix(2);
    s = s.substr(0, s.find_first_of("/?#"));
    const std::size_t at = s.rfind('@');
    if (at != std::string_view::npos) s.remove_prefix(at + 1);
    return !s.empty() && s[0] != ':';
}

// scheme ":" then at least one more character, all printable ASCII with no space.
// Other text must be encoded: "%C3%A9" for an e with an accent. The scheme is a letter followed by letters, digits,
// "+", "-" or "." (RFC 3986). "https://example.org/fw" and "mailto:a@b.c"
// pass. "example.org/fw" fails, because it has no scheme. With the scheme http
// or https there must be a host (RFC 9110), so "https://" fails. The host can be
// any text with those characters.
constexpr bool is_url(std::string_view s) {
    if (s.empty() || !is_alpha(s[0])) return false;
    std::size_t i = 1;
    while (i < s.size() && (is_alnum(s[i]) || s[i] == '+' || s[i] == '-' || s[i] == '.')) ++i;
    if (i + 1 >= s.size() || s[i] != ':') return false;
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c <= ' ' || c >= 0x7f) return false;
    }
    return !is_http(s.substr(0, i)) || has_host(s.substr(i + 1));
}

// Six pairs of hex digits, all separated by ':' or all by '-'.
constexpr bool is_mac(std::string_view s) {
    if (s.size() != 17) return false;
    const char separator = s[2];
    if (separator != ':' && separator != '-') return false;
    for (std::size_t i = 0; i < 17; ++i) {
        const bool at_separator = i % 3 == 2;
        if (at_separator ? s[i] != separator : !is_hex(s[i])) return false;
    }
    return true;
}

// 8-4-4-4-12 hex digits, so 36 characters with hyphens at 8, 13, 18 and 23.
// Any version and any case.
constexpr bool is_uuid(std::string_view s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < 36; ++i) {
        const bool at_hyphen = i == 8 || i == 13 || i == 18 || i == 23;
        if (at_hyphen ? s[i] != '-' : !is_hex(s[i])) return false;
    }
    return true;
}

// Well-formed UTF-8 as the Unicode standard defines it (table 3-7): no
// overlong forms, no surrogates, nothing above U+10FFFF, no truncated
// sequence at the end.
template <typename It>
constexpr bool is_utf8(It it, It end) {
    auto byte = [](auto c) { return static_cast<unsigned>(static_cast<unsigned char>(c)); };
    auto in = [](unsigned b, unsigned lo, unsigned hi) { return b >= lo && b <= hi; };
    while (it != end) {
        const unsigned lead = byte(*it++);
        if (lead < 0x80) continue;
        unsigned lo = 0x80, hi = 0xBF;  // the range for the second byte
        int continuation = 0;
        if (in(lead, 0xC2, 0xDF)) {
            continuation = 1;
        } else if (in(lead, 0xE0, 0xEF)) {
            continuation = 2;
            if (lead == 0xE0) lo = 0xA0;
            if (lead == 0xED) hi = 0x9F;
        } else if (in(lead, 0xF0, 0xF4)) {
            continuation = 3;
            if (lead == 0xF0) lo = 0x90;
            if (lead == 0xF4) hi = 0x8F;
        } else {
            return false;
        }
        for (int i = 0; i < continuation; ++i) {
            if (it == end || !in(byte(*it++), lo, hi)) return false;
            lo = 0x80;
            hi = 0xBF;
        }
    }
    return true;
}

// s without its first n bytes. Here and below, no s[0], substr or remove_prefix: they can check
// their argument, and a program with no C++ runtime library cannot link that.
constexpr std::string_view after(std::string_view s, std::size_t n) { return {s.data() + n, s.size() - n}; }

// The number of bytes in the UTF-8 character at the start of s, which is not empty. A byte
// that is not part of a well-formed character is one of its own.
constexpr std::size_t character_size(std::string_view s) {
    const auto lead = static_cast<unsigned char>(*s.data());
    const std::size_t size = lead < 0xC0 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    if (s.size() < size) return 1;
    const std::string_view character(s.data(), size);
    return is_utf8(character.begin(), character.end()) ? size : 1;
}

constexpr bool has_character(std::string_view s, std::string_view character) {
    while (!s.empty()) {
        const std::size_t size = character_size(s);
        if (std::string_view(s.data(), size) == character) return true;
        s = after(s, size);
    }
    return false;
}

// True if every character of s is in `allowed`. If all of those are ASCII, each byte is a
// character. If not, a byte alone can be in `allowed` and its character not.
constexpr bool only_characters(std::string_view s, std::string_view allowed) {
    bool ascii = true;
    for (char c : allowed) ascii = ascii && static_cast<unsigned char>(c) < 0x80;
    if (ascii) return s.find_first_not_of(allowed) == std::string_view::npos;
    while (!s.empty()) {
        const std::size_t size = character_size(s);
        if (!has_character(allowed, std::string_view(s.data(), size))) return false;
        s = after(s, size);
    }
    return true;
}

constexpr std::size_t count_characters(std::string_view s) {
    std::size_t count = 0;
    for (; !s.empty(); ++count) s = after(s, character_size(s));
    return count;
}

// "1 character" or "5 characters", for the error messages.
std::string characters(const auto& count) {
    const std::string number = to_text(count);
    return number + (number == "1" ? " character" : " characters");
}

}  // namespace detail

// Every character is 0x20..0x7E: no control characters, tabs or newlines,
// and nothing outside ASCII. Text that is safe to log or show on a display.
struct Printable {
    static constexpr bool passes(const detail::utf8_text& s) {
        for (char c : s) {
            if (c < 0x20 || c > 0x7E) return false;
        }
        return true;
    }
    static std::string requirement() { return "printable ASCII"; }
};

// At least one character is not a space, a tab, or one of "\n\v\f\r". So empty
// text fails, and so does "   ". It knows only the spaces of ASCII: a no-break
// space (U+00A0) counts as a character.
struct NotBlank {
    static constexpr bool passes(const detail::utf8_text& s) {
        return s.find_first_not_of(" \t\n\v\f\r") != std::string_view::npos;
    }
    static std::string requirement() { return "not blank"; }
};

// The number of characters in UTF-8 text. The size rules count bytes: an "e" with an accent
// is one character, and has a size of 2. A character is a Unicode code point, as for
// maxLength in a JSON Schema and VARCHAR(40) in PostgreSQL. So an emoji made of parts is
// more than one. A byte that is not well-formed UTF-8 counts as one: put Utf8 first if
// that must fail.
template <std::size_t N>
struct CharactersIs {
    static constexpr std::size_t count = N;
    static constexpr bool passes(const detail::utf8_text& s) { return detail::count_characters(s) == N; }
    static std::string requirement() { return detail::characters(N); }
};

template <std::size_t N>
struct CharactersAtLeast {
    static constexpr std::size_t min = N;
    static constexpr bool passes(const detail::utf8_text& s) { return detail::count_characters(s) >= N; }
    static std::string requirement() { return ">= " + detail::characters(N); }
};

template <std::size_t N>
struct CharactersAtMost {
    static constexpr std::size_t max = N;
    static constexpr bool passes(const detail::utf8_text& s) { return detail::count_characters(s) <= N; }
    static std::string requirement() { return "<= " + detail::characters(N); }
};

namespace detail {
template <std::size_t Lo, std::size_t Hi>
constexpr bool in_order<CharactersAtLeast<Lo>, CharactersAtMost<Hi>> = Lo <= Hi;
}  // namespace detail

template <std::size_t Lo, std::size_t Hi>
using CharactersBetween = AllOf<CharactersAtLeast<Lo>, CharactersAtMost<Hi>>;

template <fixed_string Prefix>
struct StartsWith {
    static constexpr std::string_view prefix = Prefix.view();
    static constexpr bool passes(const detail::utf8_text& s) { return s.starts_with(Prefix.view()); }
    static std::string requirement() { return "starting with " + detail::quoted(Prefix.view()); }
};

template <fixed_string Suffix>
struct EndsWith {
    static constexpr std::string_view suffix = Suffix.view();
    static constexpr bool passes(const detail::utf8_text& s) { return s.ends_with(Suffix.view()); }
    static std::string requirement() { return "ending with " + detail::quoted(Suffix.view()); }
};

template <fixed_string Part>
struct Contains {
    static constexpr std::string_view part = Part.view();
    static constexpr bool passes(const detail::utf8_text& s) {
        return s.find(Part.view()) != std::string_view::npos;
    }
    static std::string requirement() { return "containing " + detail::quoted(Part.view()); }
};

// Passes if every character is in Allowed. Combine with NonEmpty if the
// empty string must fail. A character outside ASCII is more than one byte in UTF-8, and
// must be in Allowed as a whole.
template <fixed_string Allowed>
struct OnlyChars {
    static constexpr std::string_view chars = Allowed.view();
    static constexpr bool passes(const detail::utf8_text& s) { return detail::only_characters(s, Allowed.view()); }
    static std::string requirement() { return "only characters from " + detail::quoted(Allowed.view()); }
};

// Passes if the text is one of the given strings: InText<"debug", "info">. In
// cannot do this, because a string literal cannot be its argument. `values`
// holds the strings in a std::array.
template <fixed_string... Allowed>
struct InText {
    static_assert(sizeof...(Allowed) != 0, "InText<> passes nothing");
    static constexpr std::array<std::string_view, sizeof...(Allowed)> values{Allowed.view()...};
    static constexpr bool passes(const detail::utf8_text& s) { return ((s == Allowed.view()) || ...); }
    static std::string requirement() {
        std::string s = "one of {";
        ((s += detail::quoted(Allowed.view()) + " "), ...);
        s.back() = '}';
        return s;
    }
};

template <fixed_string... Values>
using NotInText = Not<InText<Values...>>;

// Passes if the text is a number that a T can hold, as Validated<T>::parse reads it. For
// text that stays text: Validated<std::string, AnyOf<InText<"auto">, ReadsAs<int>>>.
template <typename T, int Base>
    requires detail::parsable<T, Base>
struct ReadsAs {
    static constexpr int base = Base;
    static constexpr bool passes(const detail::utf8_text& s) {
        T number{};
        return detail::read_number<Base>(s, number) == std::errc{};
    }
    static std::string requirement() {
        using Number = typename detail::number_for<T>::type;
        if constexpr (std::is_integral_v<Number>) {
            return detail::number_requirement<Base, T>(std::errc::invalid_argument) + ", " + FitsIn<Number>::requirement();
        } else {
            return detail::number_requirement<Base, T>(std::errc::result_out_of_range);
        }
    }
};

struct Hostname {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_hostname(s); }
    static std::string requirement() { return "a hostname"; }
};

struct Ipv4Address {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_ipv4(s); }
    static std::string requirement() { return "an IPv4 address"; }
};

struct Ipv6Address {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_ipv6(s); }
    static std::string requirement() { return "an IPv6 address"; }
};

using IpAddress = AnyOf<Ipv4Address, Ipv6Address>;

struct EmailAddress {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_email(s); }
    static std::string requirement() { return "an email address"; }
};

struct Url {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_url(s); }
    static std::string requirement() { return "a URL"; }
};

struct MacAddress {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_mac(s); }
    static std::string requirement() { return "a MAC address"; }
};

struct Uuid {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::is_uuid(s); }
    static std::string requirement() { return "a UUID"; }
};

// Unlike the other text rules, this one takes any container of bytes. So it
// also works on a std::vector<uint8_t> or std::span<const std::byte> straight
// off the wire.
struct Utf8 {
    static constexpr bool passes(const detail::text_or_bytes auto& bytes) {
        if constexpr (detail::has_bytes<decltype(bytes)>) {
            return detail::is_utf8(std::begin(bytes), std::end(bytes));
        } else {
            const detail::utf8_text s = bytes;   // a const char*. An error for a list of int.
            return detail::is_utf8(s.begin(), s.end());
        }
    }
    static std::string requirement() { return "well-formed UTF-8"; }
};

// ---------------------------------------------------------------------------
// Rules against a variable
// ---------------------------------------------------------------------------
//
// The rules above take their bound as a constant. The rules below take a
// REFERENCE to a variable, so the bound can change while the program runs:
//
//     inline std::atomic<int16_t> stock_on_hand{250};
//     using InStock = Validated<int16_t, Positive, AtMostVar<stock_on_hand>>;
//
// The variable must have static storage duration: a namespace-scope
// variable (`inline` or `extern` in a header), or a static data member. Each
// rule reads the variable when a value is built, and never again. A value
// built before the variable changed is not re-checked. The type proves
// "passed the bound in force at construction", not "passes the bound now".
// Re-run try_from on the raw value when the bound changes, if that matters.
//
// The rule reads the variable with no lock. If another thread writes it,
// make it a std::atomic. The rules read an atomic with load().
//
// A rule bound to a mutable variable cannot run at compile time, because the
// answer is not known at compile time. `constexpr InStock x{1};` fails the
// build. The other rules on the same type still run at compile time, and a
// Var rule bound to a `constexpr` variable does too.
//
// Rules are matched by type for refinement and widening (section 3).
// AtMostVar<stock_on_hand> is the same type wherever it is spelled, so it
// widens like any other rule.

namespace detail {

// The current value of a variable: load() for a std::atomic, a copy otherwise.
template <typename V>
constexpr auto current(const V& var) {
    if constexpr (requires { var.load(); }) {
        return var.load();
    } else {
        return var;
    }
}

// A container with a key and a value in each element: std::map, std::unordered_map, and so on.
template <typename C>
concept map = requires(const C& c) {
    typename C::mapped_type;
    requires std::same_as<std::remove_cvref_t<decltype((*std::begin(c)).first)>, typename C::key_type>;
};

// True if V is the type of an element of the map C, with a const key or not.
template <typename C, typename V>
concept entry_of = std::is_same_v<V, std::pair<const typename C::key_type, typename C::mapped_type>> ||
                   std::is_same_v<V, std::pair<typename C::key_type, typename C::mapped_type>>;

// What InVar compares a V with: the key of an element of a map, or the element of any
// other container. Also the element of a map, if a V compares only with that. The key is
// first, because a JSON value compares with both. The type decides first: with some types,
// such as a std::pair and a std::tuple in C++23, the test of == is an error itself. With no
// V, this gives what the message shows.
template <typename C, typename V = void>
constexpr const auto& listed(const auto& element) {
    if constexpr (!map<bare_type<C>>) return element;
    else if constexpr (std::is_void_v<V> || std::is_same_v<V, typename bare_type<C>::key_type>) return element.first;
    else if constexpr (entry_of<bare_type<C>, V>) return element;
    else if constexpr (requires(const V& v) { v == element.first; } || !requires(const V& v) { v == element; }) return element.first;
    else return element;
}
template <typename C>
using listed_type = decltype(detail::listed<C>(*std::begin(std::declval<C&>())));

// A set or a map that finds a V by its key: std::set, std::unordered_map, and so on. V is
// the type of the key, or both are text. With another number, find() would
// convert it: -1 is in a std::set<unsigned> that has 4294967295.
template <typename C, typename V>
concept finds = requires(const C& c, const V& v) {
    requires std::same_as<typename C::key_type, typename C::value_type> || map<C>;
    requires std::same_as<V, typename C::key_type> || (text<V> && text<typename C::key_type>);
    c.find(v) == c.end();
};

// The container of an InVar. MSVC does not compile a `for` over the template argument itself
// if that is an array: `inline constexpr int sizes[] = {1, 2, 5};`.
template <typename C>
constexpr C& list_of(C& container) { return container; }

// The most bytes of a list of values that a message shows, before the last one.
inline constexpr std::size_t shown_list_bytes = 500;

}  // namespace detail

template <auto& Min>
struct AtLeastVar {
    static constexpr bool passes(detail::has_at_least<decltype(detail::current(Min))> auto v) {
        return detail::at_least(v, detail::current(Min));
    }
    static std::string requirement() { return ">= " + detail::to_text(detail::current(Min)); }
};

template <auto& Max>
struct AtMostVar {
    static constexpr bool passes(detail::has_at_most<decltype(detail::current(Max))> auto v) {
        return detail::at_most(v, detail::current(Max));
    }
    static std::string requirement() { return "<= " + detail::to_text(detail::current(Max)); }
};

template <auto& N>
struct LessThanVar {
    static constexpr bool passes(detail::has_less_than<decltype(detail::current(N))> auto v) {
        return detail::less_than(v, detail::current(N));
    }
    static std::string requirement() { return "< " + detail::to_text(detail::current(N)); }
};

template <auto& N>
struct GreaterThanVar {
    static constexpr bool passes(detail::has_greater_than<decltype(detail::current(N))> auto v) {
        return detail::greater_than(v, detail::current(N));
    }
    static std::string requirement() { return "> " + detail::to_text(detail::current(N)); }
};

// If the variable is 0, only 0 passes. There is no division by zero.
template <auto& N>
struct MultipleOfVar {
    static constexpr bool passes(detail::has_remainder<decltype(detail::current(N))> auto v) {
        const auto n = detail::current(N);
        if (n == 0) return v == 0;
        return detail::multiple_of(v, n);
    }
    static std::string requirement() { return "a multiple of " + detail::to_text(detail::current(N)); }
};

template <auto& N>
using AlignedVar = MultipleOfVar<N>;

template <auto& Lo, auto& Hi>
using BetweenVar = AllOf<AtLeastVar<Lo>, AtMostVar<Hi>>;

// Passes if the value is representable in an unsigned field of Bits bits.
// The runtime counterpart of FitsInBits<N>. A negative Bits passes nothing.
template <auto& Bits>
struct FitsInBitsVar {
    static constexpr bool passes(detail::bit_field auto value) {
        const auto v = detail::bare(value);
        const auto n = +detail::current(Bits);   // the number of a Validated or of an enum
        using Number = std::remove_cvref_t<decltype(detail::bare(detail::current(Bits)))>;
        static_assert(!std::is_same_v<Number, bool> && !detail::is_character<Number>,
                      "The variable of FitsInBitsVar is a bool or a character, and not a number of bits");
        constexpr auto d = std::numeric_limits<unsigned long long>::digits;
        if (std::cmp_less(n, 0)) return false;
        if (std::cmp_greater_equal(n, d)) {
            return v >= 0;  // every non-negative value fits. See FitsInBits.
        }
        // n is in [0, d) here, so masking by d - 1 is a runtime no-op; it
        // stops the compiler folding a constexpr n into an out-of-range
        // shift count and emitting -Wshift-count-* (cf. FitsInBits).
        return v >= 0 && static_cast<unsigned long long>(v) < (1ULL << (n & (d - 1)));
    }
    static std::string requirement() {
        return "representable in " + detail::to_text(detail::current(Bits)) + " bits";
    }
};

template <auto& Mask>
struct OnlyBitsVar {
    static constexpr bool passes(detail::has_bits<decltype(detail::current(Mask))> auto v) {
        return detail::only_bits(v, detail::current(Mask));
    }
    static std::string requirement() {
        return "within bit mask " + detail::to_text(detail::current(Mask));
    }
};

template <auto& Mask>
struct HasBitsVar {
    static constexpr bool passes(detail::has_bits<decltype(detail::current(Mask))> auto v) {
        return detail::all_bits(v, detail::current(Mask));
    }
    static std::string requirement() {
        return "with bit mask " + detail::to_text(detail::current(Mask)) + " set";
    }
};

// Passes if the value is in the container that Allowed names. Any container
// you can iterate: std::vector, std::array, std::set, and so on. Of a std::map or a
// std::unordered_map, the value must be one of the keys. A set and a map find the
// value by its key. Any other container is read from the start. The message shows
// the first values if the list is long: "one of {1 2 3 ... (1000 values)}".
template <auto& Allowed>
struct InVar {
    static constexpr bool passes(const detail::has_equal<detail::listed_type<decltype(Allowed)>> auto& v) {
        using C = std::remove_cvref_t<decltype(Allowed)>;
        using V = std::remove_cvref_t<decltype(v)>;
        if constexpr (detail::finds<C, V>) {
            // The set can have a comparison of its own, and a std::set finds a NaN
            // that it does not have. So the value that it finds must be equal too.
            const auto found = Allowed.find(v);
            if (found != Allowed.end()) {
                if (detail::is_entry(v, detail::listed<C, V>(*found))) return true;
            } else if constexpr (!detail::names<V, detail::listed_type<decltype(Allowed)>>) {
                return false;   // a set of `const char*` can compare addresses, so it needs the loop
            }
        }
        for (const auto& a : detail::list_of(Allowed)) {
            if (detail::is_entry(v, detail::listed<C, V>(a))) return true;
        }
        return false;
    }
    static std::string requirement() {
        std::string s = "one of {";
        for (const auto& a : detail::list_of(Allowed)) {
            if (s.size() > detail::shown_list_bytes) {
                s += "... ";
                if constexpr (requires { std::size(Allowed); }) s += "(" + std::to_string(std::size(Allowed)) + " values) ";
                break;
            }
            s += detail::entry_text(detail::listed<decltype(Allowed)>(a)) + " ";
        }
        if (s.back() == ' ') s.back() = '}'; else s += '}';
        return s;
    }
};

template <auto& Values>
using NotInVar = Not<InVar<Values>>;

// Container sizes. The variable holds a count, for example a std::size_t.
template <auto& N>
struct SizeIsVar {
    static constexpr bool passes(const detail::has_size auto& c) { return detail::equal(std::size(c), detail::current(N)); }
    static std::string requirement() { return "of size " + detail::to_text(detail::current(N)); }
};

template <auto& N>
struct SizeAtLeastVar {
    static constexpr bool passes(const detail::has_size auto& c) { return detail::at_least(std::size(c), detail::current(N)); }
    static std::string requirement() { return "of size >= " + detail::to_text(detail::current(N)); }
};

template <auto& N>
struct SizeAtMostVar {
    static constexpr bool passes(const detail::has_size auto& c) { return detail::at_most(std::size(c), detail::current(N)); }
    static std::string requirement() { return "of size <= " + detail::to_text(detail::current(N)); }
};

template <auto& Lo, auto& Hi>
using SizeBetweenVar = AllOf<SizeAtLeastVar<Lo>, SizeAtMostVar<Hi>>;

namespace detail {

// The text of a variable in a message.
template <typename V>
std::string quoted_variable(V& v) {
    if constexpr (has_secret<std::remove_const_t<V>>) return "(secret)";
    else return with_text(v, [](std::string_view s) { return quoted(s); });
}

}  // namespace detail

// Text. The variable is anything that converts to std::string_view, for
// example a std::string, or a std::u8string.
template <auto& Prefix>
struct StartsWithVar {
    static constexpr bool passes(const detail::utf8_text& s) {
        return detail::with_text(Prefix, [&](std::string_view prefix) { return s.starts_with(prefix); });
    }
    static std::string requirement() { return "starting with " + detail::quoted_variable(Prefix); }
};

template <auto& Suffix>
struct EndsWithVar {
    static constexpr bool passes(const detail::utf8_text& s) {
        return detail::with_text(Suffix, [&](std::string_view suffix) { return s.ends_with(suffix); });
    }
    static std::string requirement() { return "ending with " + detail::quoted_variable(Suffix); }
};

template <auto& Part>
struct ContainsVar {
    static constexpr bool passes(const detail::utf8_text& s) {
        return detail::with_text(Part, [&](std::string_view part) { return s.find(part) != std::string_view::npos; });
    }
    static std::string requirement() { return "containing " + detail::quoted_variable(Part); }
};

template <auto& N>
struct CharactersIsVar {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::equal(detail::count_characters(s), detail::current(N)); }
    static std::string requirement() { return detail::characters(detail::current(N)); }
};

template <auto& N>
struct CharactersAtLeastVar {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::at_least(detail::count_characters(s), detail::current(N)); }
    static std::string requirement() { return ">= " + detail::characters(detail::current(N)); }
};

template <auto& N>
struct CharactersAtMostVar {
    static constexpr bool passes(const detail::utf8_text& s) { return detail::at_most(detail::count_characters(s), detail::current(N)); }
    static std::string requirement() { return "<= " + detail::characters(detail::current(N)); }
};

template <auto& Lo, auto& Hi>
using CharactersBetweenVar = AllOf<CharactersAtLeastVar<Lo>, CharactersAtMostVar<Hi>>;

template <auto& Allowed>
struct OnlyCharsVar {
    static constexpr bool passes(const detail::utf8_text& s) {
        return detail::with_text(Allowed, [&](std::string_view allowed) { return detail::only_characters(s, allowed); });
    }
    static std::string requirement() { return "only characters from " + detail::quoted_variable(Allowed); }
};

// ---------------------------------------------------------------------------
// One-off rules
// ---------------------------------------------------------------------------

namespace detail {

template <auto Member>
constexpr bool member_of(auto& object) {
    if constexpr (std::is_member_function_pointer_v<decltype(Member)>) {
        static_assert(!std::is_pointer_v<std::decay_t<decltype((object.*Member)())>>,
                      "The member in Satisfies gives a pointer. Use a lambda that compares it with nullptr");
        return static_cast<bool>((object.*Member)());
    } else {
        static_assert(!std::is_array_v<std::remove_reference_t<decltype(object.*Member)>>,
                      "The member in Satisfies is an array. That is always true. Use a lambda");
        static_assert(!std::is_pointer_v<std::remove_cvref_t<decltype(object.*Member)>>,
                      "The member in Satisfies is a pointer. Use a lambda that compares it with nullptr");
        return static_cast<bool>(object.*Member);
    }
}
template <typename V, typename Class>
using volatile_like = std::conditional_t<std::is_volatile_v<V>, volatile Class, Class>;

// Predicate(v), or the member of v that Predicate points to. This is std::invoke, but
// <functional> adds much compile time. It makes a reference to the class of the member
// first, because GCC can warn (-Wstrict-aliasing) about a call through a derived class.
template <auto Predicate, typename V>
constexpr bool satisfied(const V& v) {
    if constexpr (!std::is_member_pointer_v<decltype(Predicate)>) {
        static_assert(std::is_convertible_v<decltype(Predicate(v)), bool>, "The function in Satisfies does not give a bool");
        return detail::holds<Predicate>(v);
    } else {
        static_assert(std::is_invocable_r_v<bool, decltype(Predicate), const typename held<V>::type&>,
                      "The member in Satisfies is not in this class, is not const, has parameters, or does not give a bool");
        using Class = typename decltype(detail::class_of(Predicate))::type;
        if constexpr (std::is_convertible_v<const V*, const volatile Class*>) {
            return member_of<Predicate>(static_cast<const volatile_like<V, Class>&>(v));
        } else if constexpr (is_validated<V> || !requires { *v; }) {
            return satisfied<Predicate>(v.get());   // or a std::reference_wrapper
        } else {
            // Not an optional: it can be empty, and no rule before this one can stop there.
            static_assert(requires { v != nullptr; } && !requires { v.has_value(); },
                          "The member in Satisfies needs the class, or a pointer to it. For a std::optional, use a lambda");
            using Object = std::remove_reference_t<decltype(*v)>;
            constexpr bool writes = std::is_lvalue_reference_v<decltype(*v)> && !std::is_const_v<Object>;
            volatile_like<Object, std::conditional_t<writes, Class, const Class>>& object = *v;
            return member_of<Predicate>(object);
        }
    }
}

}  // namespace detail

// Satisfies makes a one-off rule from a function or a lambda, with no struct to
// write. In a header, give the function a name:
//
//     constexpr bool solo_or_pairs(int n) { return n == 1 || n % 2 == 0; }
//     using PlayerCount = Validated<int, Satisfies<solo_or_pairs, "1 or an even number">>;
//
// The parameter must take every number of the T. This function does not compile for a
// double, because C++ would cut 2.5 to 2 before the call.
//
// For a class, it also takes a const member function with no parameters, or a data member:
// Satisfies<&Order::is_paid, "a paid order">. The T can be a pointer to the class. Put
// NotNull first then. It cannot be a std::optional, because it can be empty. The member cannot
// be a pointer: a function that returns the problem or nullptr would mean the opposite.
//
// A lambda in the `using` line makes a different type in each .cc file, so a
// function that takes one cannot be called from another file: "undefined
// reference". That is a rule of C++, and this header cannot detect it.
template <auto Predicate, fixed_string Description>
struct Satisfies {
    static constexpr std::string_view description = Description.view();
    static constexpr bool passes(const detail::fits_predicate<Predicate> auto& v) { return detail::satisfied<Predicate>(v); }
    static std::string requirement() { return Description.data; }
};

// ============================================================================
// Combining types
// ============================================================================
//
// Three ways to make a Validated type out of two or more others with the
// same T. Each is named by what a value has to do:
//
//   Both<A, B, ...>    every rule of every type, duplicates removed. Narrower
//                      than each of them, so it widens to each one with no check.
//   Common<A, B, ...>  only the rules every type has. Wider than each of
//                      them, so each one widens to it with no check.
//   Either<A, B, ...>  all the rules of at least one type. One AnyOf rule.
//
// Rules are matched by type, as for widening. Either makes a new rule type,
// so an A does not widen to Either<A, B> by itself. Write Either<A, B>{a}.

namespace detail {

template <typename... Rs>
struct rules {};

template <typename V>
struct traits;
template <typename T, typename... Rs>
struct traits<Validated<T, Rs...>> {
    using value_type = T;
    using rules = detail::rules<Rs...>;
    using all_of = AllOf<Rs...>;
};

template <typename T, typename List>
struct make;
template <typename T, typename... Rs>
struct make<T, rules<Rs...>> {
    using type = Validated<T, Rs...>;
};

// rules<A...>, rules<B...>, ... joined into one list.
template <typename... Lists>
struct concat {
    using type = rules<>;
};
template <typename... A>
struct concat<rules<A...>> {
    using type = rules<A...>;
};
template <typename... A, typename... B, typename... Lists>
struct concat<rules<A...>, rules<B...>, Lists...> : concat<rules<A..., B...>, Lists...> {};

// rules<...> without duplicates. The first occurrence stays.
template <typename Acc, typename... Rs>
struct unique {
    using type = Acc;
};
template <typename... Acc, typename R, typename... Rs>
struct unique<rules<Acc...>, R, Rs...>
    : unique<std::conditional_t<one_of<R, Acc...>, rules<Acc...>, rules<Acc..., R>>, Rs...> {};

template <typename List>
struct dedupe;
template <typename... Rs>
struct dedupe<rules<Rs...>> : unique<rules<>, Rs...> {};

template <typename R, typename List>
constexpr bool in_list = false;
template <typename R, typename... Rs>
constexpr bool in_list<R, rules<Rs...>> = one_of<R, Rs...>;

// The rules of the first list that are in every other list.
template <typename Acc, typename List, typename... Others>
struct common;
template <typename Acc, typename... Others>
struct common<Acc, rules<>, Others...> {
    using type = Acc;
};
template <typename... Acc, typename R, typename... Rs, typename... Others>
struct common<rules<Acc...>, rules<R, Rs...>, Others...>
    : common<std::conditional_t<(in_list<R, Others> && ...), rules<Acc..., R>, rules<Acc...>>,
             rules<Rs...>, Others...> {};

template <typename First, typename... More>
struct same_value_type {
    using type = typename traits<First>::value_type;
    static_assert((std::is_same_v<type, typename traits<More>::value_type> && ...),
                  "Both, Common and Either need Validated types with the same T");
};

template <typename First, typename... More>
struct both {
    using T = typename same_value_type<First, More...>::type;
    using joined = typename concat<typename traits<First>::rules, typename traits<More>::rules...>::type;
    using type = typename make<T, typename dedupe<joined>::type>::type;
};

template <typename First, typename... More>
struct common_of {
    using T = typename same_value_type<First, More...>::type;
    using kept = typename common<rules<>, typename traits<First>::rules, typename traits<More>::rules...>::type;
    using type = typename make<T, kept>::type;
};

template <typename First, typename... More>
struct either {
    using T = typename same_value_type<First, More...>::type;
    using type = Validated<T, AnyOf<typename traits<First>::all_of, typename traits<More>::all_of...>>;
};

}  // namespace detail

template <typename First, typename... More>
using Both = typename detail::both<First, More...>::type;

template <typename First, typename... More>
using Common = typename detail::common_of<First, More...>::type;

template <typename First, typename... More>
using Either = typename detail::either<First, More...>::type;

}  // namespace v0_8_0
}  // namespace vetted

// ============================================================================
// The standard library
// ============================================================================

// Hashes as its T does, so a Validated type works in std::unordered_map.
template <typename T, vetted::RuleFor<T>... Rules>
    requires requires(const T& v) { { std::hash<T>{}(v) } -> std::convertible_to<std::size_t>; }
struct std::hash<vetted::Validated<T, Rules...>> {
    std::size_t operator()(const vetted::Validated<T, Rules...>& v) const { return std::hash<T>{}(v.get()); }
};

// Formats as its T does, with the same format specification: "{:>8}". A type
// with the rule Secret does not format. Format get().
#if defined(__cpp_lib_format)
template <typename T, vetted::RuleFor<T>... Rules, typename Char>
    requires (std::semiregular<std::formatter<T, Char>> &&
              !vetted::detail::has_secret<vetted::Validated<T, Rules...>>)
struct std::formatter<vetted::Validated<T, Rules...>, Char> : std::formatter<T, Char> {
    template <typename Context>
    auto format(const vetted::Validated<T, Rules...>& v, Context& context) const {
        return std::formatter<T, Char>::format(v.get(), context);
    }
};
#endif

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// ============================================================================
// License
// ============================================================================
//
// MIT License
//
// Copyright (c) 2026 Paul Sorensen
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
