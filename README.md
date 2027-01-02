<p align="center">
  <img src="./assets/readme/hero.svg" width="100%" alt="vetted.hpp: a single-header C++20 library for validated types. Check a value once, where it enters; the type carries the proof after that. A raw value that passes becomes a Quantity and flows through three functions with no re-check; one that fails is rejected at the boundary.">
</p>

A `vetted::Validated<T, Rules...>` is a `T` that passes every rule. The only
way to make one is a constructor that runs the rules, so a function that
receives one can use the value without a check. You validate once, where
untrusted data enters. The type carries the proof through every layer below.

## The problem it removes

Say `handle_request()` calls `add_to_cart()`, which calls `reserve_stock()`,
and all three take an item quantity. If that number is a plain `int16_t`,
none of them knows whether the caller checked it. So they all check:

```cpp
void reserve_stock(int16_t quantity) {
    if (quantity < 1 || quantity > 1000) throw std::invalid_argument("bad quantity");
    ...
}
void add_to_cart(int16_t quantity) {
    if (quantity < 1 || quantity > 1000) throw std::invalid_argument("bad quantity");
    reserve_stock(quantity);
}
void handle_request(int16_t quantity) {
    if (quantity < 1 || quantity > 1000) throw std::invalid_argument("bad quantity");
    add_to_cart(quantity);
}
```

That is three copies of one rule. A fourth layer means a fourth copy. Change
the rule and you must find them all.

Instead, make "a checked quantity" its own type:

```cpp
using Quantity = vetted::Validated<int16_t, vetted::Positive, vetted::AtMost<1000>>;

void reserve_stock(Quantity quantity)  { ... }
void add_to_cart(Quantity quantity)    { reserve_stock(quantity); }
void handle_request(Quantity quantity) { add_to_cart(quantity); }
```

No checks anywhere. Validation is visible in one place: where untrusted data
becomes a `Quantity`.

```cpp
std::optional<Quantity> parse_quantity(std::string_view text) {
    return Quantity::parse(text);   // nullopt if it is not a number, or if any rule fails
}
```

When the value is a constant, the compiler runs the rules at build time and
names the rule that failed:

```
constexpr Quantity oops{5000};
// error: constexpr variable 'oops' must be initialized by a constant expression
// note: non-constexpr function 'rule_violated<vetted::AtMost<1000>>' cannot be used in a constant expression
```

## Is it safer? Is it faster?

Safer, yes. A missing check is a compile error. The rule lives on one line.
Every place a raw value becomes a trusted one is greppable.

Faster, a little. The wrapper is the same size as the raw type and passes in
registers. A validated call chain drops the range check from every layer.
See [docs/safety-and-performance.md](docs/safety-and-performance.md) for the
measurements and the caveats.

## Using it

Copy `include/vetted.hpp` into your project. The license is in the file, so
nothing else has to go with it. Or add it with CMake:

```cmake
include(FetchContent)
FetchContent_Declare(vetted GIT_REPOSITORY https://github.com/aedrax/vetted.hpp.git GIT_TAG v0.8.0)
FetchContent_MakeAvailable(vetted)

target_link_libraries(app PRIVATE vetted::vetted)
```

An install of your project then installs `vetted.hpp` and its CMake files too. To turn that
off, write `set(VETTED_INSTALL OFF)` before `FetchContent_MakeAvailable`. Keep it on if
your project exports a library that links to `vetted::vetted`.

Or install it (`cmake --install build --prefix /some/where`) and use
`find_package(vetted 0.8 REQUIRED)`. Either way the target is `vetted::vetted`,
and it sets C++20 for you. The install includes a version file. Before 1.0,
only the same minor version matches, because a minor release can change the API.

The header gives its version as `VETTED_VERSION_MAJOR`, `VETTED_VERSION_MINOR`
and `VETTED_VERSION_PATCH`. [CHANGELOG.md](CHANGELOG.md) lists the changes in
each release.

For vcpkg and Conan, a checkout of this repository has a port and a recipe. The
library is not in the public registry of either one. Both give the target
`vetted::vetted`, from `find_package(vetted)`:

```sh
vcpkg install vetted-hpp --overlay-ports=path/to/vetted.hpp/packaging/vcpkg
conan create path/to/vetted.hpp -s compiler.cppstd=20   # then require vetted-hpp/<version>
```

For a port of your own, pass `-DVETTED_BUILD_EXAMPLES=OFF
-DVETTED_BUILD_TESTS=OFF`. A package manager builds the library as the top-level
project, so the example and the tests are on by default.

The snippets below assume `using namespace vetted;`, as the example code does.

## How it works

<p align="center">
  <img src="./assets/readme/anatomy.svg" width="100%" alt="Anatomy of the declaration Validated of int16_t, Positive, AtMost 1000: int16_t is the value type and reads back as a plain int16_t; Positive and AtMost are rules that run in order, and each rule is a struct with a passes function and a requirement function.">
</p>

A rule is a struct with two static functions. `passes` returns whether a
value passes. `requirement` returns the condition for the error message:

```cpp
struct PowerOfTwo {
    static constexpr bool passes(auto v) { return v > 0 && (v & (v - 1)) == 0; }
    static std::string requirement() { return "a power of two"; }
};
```

The toolbox has this one already. Give your own rule another name.

`Validated` uses a C++20 concept to check that every rule has both functions.
This costs nothing at runtime. If you forget `requirement()`, the build stops
at the `using` line:

```
error: constraints not satisfied for class template 'Validated' [with T = int, Rules = <Even>]
note: because 'Rule::requirement()' would be invalid: no member named 'requirement' in 'Even'
```

GCC and MSVC give the line, but not the reason or the rule. To see them, test each rule
alone: `static_assert(vetted::RuleFor<Even, int>);`.

A rule of the toolbox that does not fit `T` stops at the same line, if `T` is a
number, text, or a `std::vector` or `std::array` of these: `Validated<std::string, Positive>`.
For any other `T`, the error comes at the first use, because the operators of a class can
come later in the file.

### Ways in

| | When | On failure |
|---|---|---|
| `Quantity{v}` | The value must never be wrong: constants, config, computed values | Throws `std::invalid_argument`, for example `value 5000: expected <= 1000`. In a `constexpr` context, the build fails instead. |
| `Quantity::try_from(v)` | Untrusted input: user text, network, files | Returns `std::nullopt` |
| `Quantity::parse(text)` | A number that arrives as text: `"250"` | Returns `std::nullopt`, also if the text is not a number or `T` cannot hold it |
| `Quantity::parse_violation(text)` | The same, when you must report why it failed | Returns the message, for example `value "abc": expected a whole number`. Returns `std::nullopt` if `parse` gives a value. In C++23, `parse_check(text)` returns the value or the message. |
| `Quantity::parse_violations(text)`, `Quantity::for_each_parse_violation(text, visit)` | A form or an API, where every problem of a number in text must go in the answer | As `violations` and `for_each_violation` below |
| `Quantity::check(v)` (C++23) | Untrusted input, when you must report why it failed | Returns `std::unexpected` with the message, for example `value 5000: expected <= 1000` |
| `Quantity::violation(v)` | The same, in C++20, where there is no `std::expected` | Returns the message. Returns `std::nullopt` if every rule passes. Makes no value. |
| `Quantity::violations(v)` | A form that shows every problem at one time | Returns a `std::vector` with the message of each rule that fails, and of each bad element of a list. Makes no value. |
| `Quantity::for_each_violation(v, visit)` | An API that gives error codes, or messages in another language | Calls `visit(rule)` for each rule that fails. Makes no value and no message. See [docs/rules.md](docs/rules.md#error-codes-and-translated-messages). |

`check` exists when the standard library defines `__cpp_lib_expected`. The
message is the same text that the exception gives: the value, then
`: expected `, then the requirement of the first rule that fails. The rules
run in order.

```cpp
std::expected<Quantity, std::string> parse_quantity(int16_t raw) {
    return Quantity::check(raw);   // "value 5000: expected <= 1000"
}

if (auto reason = Quantity::violation(raw)) {   // C++20
    log_rejected(*reason);
}
```

The result is the only sign of a failure, so the compiler warns about a line such
as `Quantity::try_from(raw);`, which checks nothing. `Quantity{raw};` on a line of
its own throws.

`parse` works for each number type that `std::from_chars` reads, and for an `enum
class` over one. The whole text must be the number: `" 250"`, `"+250"` and
`"250 items"` fail. For a `double`, libc++ needs version 20.

The base is 10, so `"0755"` is 755. For an integer you can give another one, from 2 to
36. The text has no `0x` in front:

```cpp
using Color = Validated<uint32_t, AtMost<0xFFFFFFu>>;

auto orange = Color::parse<16>("ff8800");
auto reason = Color::parse_violation<16>("0x1F");   // "value \"0x1F\": expected a whole number >= 0 in base 16"
```

In a template, write `V::template parse<16>(text)`.

A null `const char*` fails like any other bad value, so
`Port::parse(std::getenv("PORT"))` and `Name::try_from(std::getenv("USER"))` are
safe if the variable is not set. The message is `value: expected not null`. This
also applies when `T` is a `std::filesystem::path`, or another class that takes a
`const char*`.

```cpp
auto a = Quantity::parse_violation("abc");     // "value \"abc\": expected a whole number"
auto b = Quantity::parse_violation("70000");   // "value \"70000\": expected representable in a signed 16-bit integer"
auto c = Quantity::parse_violation("5000");    // "value 5000: expected <= 1000"
```

To show every problem, use `parse_violations`. If the text is not a number, that is the
only one:

```cpp
using PairQuantity = Quantity::With<Even>;

PairQuantity::parse_violations("5001");   // {"value 5001: expected <= 1000", "value 5001: expected even"}
PairQuantity::parse_violations("abc");    // {"value \"abc\": expected a whole number"}
```

`violations` and `for_each_violation` do not stop at the first failure, so each
rule must be safe for a value that failed the rules before it. `NotNull` is the
exception: if it fails, the rules after it do not run. This is so inside a `Named` and an
`AllOf` too. For a list of pointers, write `Each<AllOf<NotNull, HasMoney>>`, and not
`Each<NotNull>, Each<HasMoney>`.

`try_from`, `check` and `violation` do not throw when a rule fails. Only a
failed allocation for the message can throw `std::bad_alloc`. Like
`try_from`, they run at compile time when the value is a constant. A
passing constant gives a value (`check`) or `std::nullopt` (`violation`). A
failing constant fails the build and names the rule, as the constructor does.
The message needs `std::format` or `std::to_string`, and neither is
`constexpr`.

When `T` is an integer, a number of another type must be representable in
`T`. It is not cut down to fit:

```cpp
int raw = 65537;                            // 1 in the low 16 bits
auto quantity = Quantity::try_from(raw);    // nullopt, not a Quantity of 1
auto reason   = Quantity::violation(raw);   // "value 65537: expected representable in a signed 16-bit integer"
auto percent  = Percent::try_from(3.99);    // nullopt, not 3
```

An `enum class` takes an integer in the same way. List the values that you know:

```cpp
enum class Carrier : uint8_t { post = 1, courier = 2 };
using KnownCarrier = Validated<Carrier, In<Carrier::post, Carrier::courier>>;

auto carrier = KnownCarrier::try_from(257);   // nullopt. A cast makes Carrier::post of it.
auto reason  = KnownCarrier::violation(7);    // "value 7: expected one of {1 2}"
auto parsed  = KnownCarrier::parse("2");      // a number. The library does not know the name "courier".
```

The message is safe to log. In text, control characters, line separators and the
characters that change the text direction are escaped. Text over 100 bytes is cut,
and a type with the rule `Secret` does not show its value:

```cpp
using Password = Validated<std::string, Secret, SizeAtLeast<8>>;
auto reason = Password::violation("hunter2");   // "value: expected of size >= 8"
```

Each one also takes a less refined `Validated` type and runs only the rules
that type did not prove. See [Refining a type](#refining-a-type).

## The toolbox

`vetted.hpp` ships with these rules. Most are three lines, so add your own.

Each rule with a parameter gives it as a `static constexpr` member, so code
can read it: `AtMost<1000>::max`, `Between<0, 100>::min`, `In<1, 2, 5>::values`.
A `Validated` type gives `value_type` and `rules` (a `std::tuple` of its
rules). A program can walk them to make a JSON Schema, CLI help or docs. See
[docs/rules.md](docs/rules.md#reading-the-rules-of-a-type) for the names and
[docs/schema.md](docs/schema.md) for an example.

For the rules as text, in `--help` or next to a field of a form, call `requirement()`:

```cpp
Quantity::requirement();   // "> 0 and <= 1000"
```

| Rule | Passes when | Typical use |
|---|---|---|
| `Positive` | `v > 0` | counts, sizes |
| `NonNegative` | `v >= 0` | offsets, delays |
| `NonZero` | `v != 0` | divisors, steps (negative allowed) |
| `Even`, `Odd` | `v % 2 == 0`, `v % 2 != 0` | image sizes, vote panels |
| `AtLeast<N>`, `AtMost<N>` | `v >= N`, `v <= N` | closed ranges |
| `GreaterThan<N>`, `LessThan<N>` | `v > N`, `v < N` | open ranges, `[0, size)` |
| `Between<Lo, Hi>` | both bounds inclusive | percentages, quantities |
| `In<a, b, c>` | `v` equals one of them | shipping options, enum-like ints |
| `NotIn<a, b, c>` | `v` equals none of them | skipped floors, reserved ports |
| `PowerOfTwo` | one bit set | buffer sizes, hash tables |
| `MultipleOf<N>`, `Aligned<N>` | `v % N == 0` | time slots, disk offsets |
| `FitsInBits<N>` | `0 <= v < 2^N` | color channels, small fields |
| `FitsIn<U>` | `v` is representable in integer type `U`. A floating-point `v` must be a whole number. | a safe narrowing cast, `FitsIn<int8_t>` |
| `OnlyBits<Mask>` | no bits set outside `Mask` | permission bits |
| `HasBits<Mask>` | every bit in `Mask` set | a required read bit |
| `Finite` | not NaN, not infinity. Does not compile [with `-ffast-math`](docs/safety-and-performance.md#fast-math-removes-the-check-for-nan). | any float from outside. Put it first. |
| `NotNull` | `p != nullptr` | raw and smart pointers, `std::unique_ptr` included, but not a `std::optional`. Put it first. |
| `PortNumber` | `1 <= v <= 65535` | with `Hostname` or `IpAddress` |
| `AllOf<R...>`, `AnyOf<R...>`, `Not<R>` | combine other rules | anything the rules above cannot say alone |
| `Named<R, "text">` | `R` passes; the message says `"text"` | a readable message for a nested combinator |
| `Secret` | always. The messages do not show the value. | passwords, tokens, keys |
| `Tag<"name">` | always. It makes two types with the same rules different. See [Types that must not mix](#types-that-must-not-mix). | a width and a height |
| `Satisfies<function, "text">` | the function returns true | one-off rules that do not deserve a struct |

For containers, any `T` with a `size()` that you can iterate: strings,
vectors, arrays, spans.

| Rule | Passes when |
|---|---|
| `NonEmpty` | `size() != 0` |
| `SizeIs<N>`, `SizeAtLeast<N>`, `SizeAtMost<N>` | `size()` compared with `N`. For text, that is the number of bytes. |
| `SizeBetween<Lo, Hi>` | both bounds inclusive |
| `Each<R>` | every element passes `R`, for example `Each<Between<0, 100>>`. The message has the index of the element that fails, from 0. |
| `Sorted` | ascending, equal neighbors allowed. The message has the first element out of place. An iterator of your own needs an `it++` that returns the old position. For floating-point numbers, put `Each<Finite>` before it and before `Unique`: NaN has no order and equals nothing. |
| `Unique` | no two elements equal. The message has the first element that comes again. Compares every pair, so put a size limit before it: `SizeAtMost<1000>, Unique`. A sorted list of numbers or text takes one pass. Not for a stream, because this reads the list more than once. |

For text, any `T` that converts to `std::string_view`, and a `std::u8string` or a
`std::u8string_view`. The named shapes check
the form of the text, at compile time when it is a constant. They do not
resolve names and do not cover every corner of the RFCs. The header states
exactly what each rule accepts.

| Rule | Passes when |
|---|---|
| `StartsWith<"...">`, `EndsWith<"...">`, `Contains<"...">` | the text has that prefix, suffix or part |
| `CharactersIs<N>`, `CharactersAtLeast<N>`, `CharactersAtMost<N>`, `CharactersBetween<Lo, Hi>` | the number of characters in UTF-8 text compared with `N`. `"日本"` has 2 characters and a `size()` of 6. See [docs/rules.md](docs/rules.md#characters-and-bytes). |
| `OnlyChars<"...">` | every character is in the set |
| `InText<"a", "b">`, `NotInText<"a", "b">` | the text is one of the strings, or none of them |
| `ReadsAs<T>`, `ReadsAs<T, Base>` | the text is a number that a `T` can hold, as `parse` reads it. For text that stays text: `AnyOf<InText<"auto">, ReadsAs<int>>`. A `ReadsAs<double>` also takes `nan` and `inf`. |
| `NotBlank` | at least one character is not an ASCII space, tab or newline. `NonEmpty` accepts `"   "`. |
| `Printable` | every character is `0x20..0x7E`: no control characters, nothing outside ASCII |
| `Utf8` | well-formed UTF-8. Also takes a container of bytes. |
| `Hostname` | dot-separated labels of letters, digits and hyphens. `localhost` passes. An IP address does not, and neither does a wrong one, such as `192.168.1.999`. |
| `Ipv4Address`, `Ipv6Address`, `IpAddress` | four dotted octets; eight hex groups with one optional `::`; either |
| `EmailAddress` | `local@domain` with at least one dot in the domain |
| `Url` | a scheme, a colon, and something after it. ASCII with no whitespace. `http` and `https` need a host too. |
| `MacAddress` | six hex pairs, all `:` or all `-` separated |
| `Uuid` | `8-4-4-4-12` hex digits, any case |

```cpp
using WebhookUrl = Validated<std::string_view, Url, StartsWith<"https://">>;
constexpr WebhookUrl default_hook{"https://example.org/hooks"};   // the compiler checks the shape
```

For a bound that changes while the program runs, each rule with a parameter
has a `Var` form. It takes a reference to a variable instead of a constant.
The variable must have static storage duration. The rule reads it each time
a value is built, and never again.

| Rule | The same check as |
|---|---|
| `AtLeastVar<v>`, `AtMostVar<v>`, `GreaterThanVar<v>`, `LessThanVar<v>` | `AtLeast<N>` and the others, with `v` as the bound |
| `BetweenVar<lo, hi>` | `Between<Lo, Hi>` |
| `InVar<c>`, `NotInVar<c>` | `In<...>`, `NotIn<...>`, where `c` is a container of allowed values, or a `std::map` with those values as its keys. For a long list, use a `std::set` or a `std::unordered_set`. |
| `MultipleOfVar<v>`, `AlignedVar<v>` | `MultipleOf<N>`. If `v` is 0, only 0 passes. |
| `FitsInBitsVar<v>`, `OnlyBitsVar<v>`, `HasBitsVar<v>` | `FitsInBits<N>`, `OnlyBits<Mask>`, `HasBits<Mask>` |
| `SizeIsVar<v>`, `SizeAtLeastVar<v>`, `SizeAtMostVar<v>`, `SizeBetweenVar<lo, hi>` | the size rules |
| `CharactersIsVar<v>`, `CharactersAtLeastVar<v>`, `CharactersAtMostVar<v>`, `CharactersBetweenVar<lo, hi>` | the rules for the number of characters |
| `StartsWithVar<s>`, `EndsWithVar<s>`, `ContainsVar<s>`, `OnlyCharsVar<s>` | the text rules, where `s` converts to `std::string_view` |

```cpp
inline std::atomic<int16_t> stock_on_hand{250};     // another thread updates this
using InStockQuantity = Quantity::With<AtMostVar<stock_on_hand>>;
```

A value built before the variable changed is not re-checked. See
[docs/rules.md](docs/rules.md#rules-against-a-variable).

`Satisfies` is the escape hatch. It makes a rule from a function:

```cpp
constexpr bool solo_or_pairs(int players) { return players == 1 || players % 2 == 0; }

using PlayerCount = Validated<int, Satisfies<solo_or_pairs, "1 or an even number">>;
```

The parameter must hold every number of the `T`. This function does not compile for
a `double` or an `int64_t`, because C++ would cut the number before the call.

It also takes a `const` member function with no parameters, or a data member. The `T` is
the class, or a pointer to it:

```cpp
struct Order { bool paid; bool is_paid() const { return paid; } };

using PaidOrder    = Validated<Order, Satisfies<&Order::is_paid, "a paid order">>;
using PaidOrderPtr = Validated<const Order*, NotNull, Satisfies<&Order::is_paid, "a paid order">>;
```

The member cannot be a pointer, or a function that returns one. Use a lambda that compares it
with `nullptr`.

A lambda works too, but give it a name in a header: `inline constexpr auto
solo_or_pairs = [](int players) { ... };`. A lambda written in the `using` line
makes a different type in each `.cc` file. Then a function that takes a
`PlayerCount` cannot be called from another file, and the linker says "undefined
reference".

GCC 15 and older read a `>` in a lambda in the `using` line as the end of the list. So
`Satisfies<[](int n) { return n > 5; }, "more than 5">` does not compile there. Give
the lambda a name, or write `(n > 5)`.

For text that must match a pattern, see
[A regular expression](docs/rules.md#a-regular-expression).

### Chaining rules

List rules. They run in order and stop at the first failure:

```cpp
using ChunkSize = Validated<int32_t, PowerOfTwo, AtMost<65536>>;
```

Rules can take template parameters, bundle into named combinations like
`Between<Lo, Hi>`, and nest with `AllOf`, `AnyOf` and `Not`. See
[docs/rules.md](docs/rules.md).

## Validated types in structs

Validated types compose like any other member. A struct of validated fields
carries the same guarantee as its parts. Its layout is identical to the raw
version. A rule can span several fields. Keep wire formats raw and convert
once at the boundary. See [docs/structs.md](docs/structs.md).

## Refining a type

A type can take more rules without a repeat of the rules it has:

```cpp
using Quantity     = Validated<int16_t, Positive, AtMost<1000>>;
using GiftQuantity = Quantity::With<AtMost<5>>;   // gift wrap for at most 5 items
```

A `GiftQuantity` is accepted wherever a `Quantity` is, with no conversion
written and no re-check, because its rules include every `Quantity` rule. The
conversion makes a new value, so [a string is copied](docs/safety-and-performance.md#a-conversion-copies-the-value).
The other direction is explicit, like construction from a raw value, and runs
only the rule a `Quantity` did not already prove:

```cpp
void gift_wrap(GiftQuantity quantity) { reserve_stock(quantity); }   // takes a Quantity: fine

if (auto gift = GiftQuantity::try_from(quantity)) gift_wrap(*gift);  // checks AtMost<5> only
```

`GiftQuantity::check(quantity)` and `GiftQuantity::violation(quantity)` do
the same, and give the message `value 250: expected <= 5`.

Rules are matched by type, so `Between<0, 100>` and the pair `AtLeast<0>,
AtMost<100>` are different rules. The order of rules does not affect
conversion.

Two types with a different `T` convert in the same way in two cases: a
`std::string` to a `std::string_view` (or a `std::wstring` to its view), and a pointer to a
pointer to `const` or to a base class. See [docs/rules.md](docs/rules.md#types-with-a-related-t).

```cpp
void greet(Validated<std::string_view, NonEmpty> name);
void show(Validated<const Account*, NotNull> account);

greet(name);      // a Validated<std::string, NonEmpty>: no copy, no check
show(account);    // a Validated<Account*, NotNull>
```

## Types that must not mix

A `using` line gives a name to a list of rules. Two types with the same `T` and
the same rules are one type, so this compiles with the arguments swapped:

```cpp
using Width  = Validated<int, Positive>;
using Height = Validated<int, Positive>;   // the same type as Width

void resize(Width width, Height height);
resize(height, width);                     // compiles
```

Add a `Tag` to each one, and it does not:

```cpp
using Width  = Validated<int, Positive, Tag<"width">>;
using Height = Validated<int, Positive, Tag<"height">>;

resize(height, width);                     // error: no conversion from Height to Width
```

A tag is a rule that always passes, so everything else works as before. Both
types convert to a `Validated<int, Positive>`. `Height{width}` compiles, because
it is explicit. Both still read out as an `int`, so `width == height` and
`width + height` compile too.

## Combining types

Two or more types with the same `T` combine in three ways, each named by
what a value has to do:

```cpp
using PairQuantity  = Quantity::With<Even>;                  // shoes come in pairs

using GiftPair      = Both<GiftQuantity, PairQuantity>;      // Positive, AtMost<1000>, AtMost<5>, Even
using AnyQuantity   = Common<GiftQuantity, PairQuantity>;    // Positive, AtMost<1000>: Quantity again
using PromoQuantity = Either<GiftQuantity, PairQuantity>;    // all of one list, or all of the other
```

| | Rules | Conversions |
|---|---|---|
| `Both<A, B>` | every rule of both, no duplicates | widens to `A` and to `B` with no check |
| `Common<A, B>` | only the rules both have | `A` and `B` widen to it with no check |
| `Either<A, B>` | one `AnyOf` rule | explicit only. See [docs/rules.md](docs/rules.md). |

## Limits

- The guarantee is only as good as the rules. Test them.
- A rule promises exactly what it says and no more. If a function needs
  `offset + length` to fit, the type must promise that, not only `>= 0`.
- Arithmetic on a validated value gives a plain `T`, so the proof does not
  survive math. Reading out is free. Only going in is guarded.
- A moved-from value carries no proof. After `b = std::move(a)`, a validated
  string `a` can be empty, even with `NonEmpty`. Numbers are not affected. See
  [docs/safety-and-performance.md](docs/safety-and-performance.md#a-moved-from-value-carries-no-proof).
- A validated `std::string_view`, `std::span` or pointer does not own its data.
  If other code changes the data, the value can stop passing. See
  [docs/safety-and-performance.md](docs/safety-and-performance.md#a-view-does-not-own-what-it-proved).
- It says "this number is in range" and nothing else. It is not memory safety
  or thread safety.

## The example

`examples/` holds a small online-shop program that uses everything above:
the call chain before and after, the parsing boundary, structs of validated
fields, and one line per rule in the toolbox.

```sh
cmake -S . -B build && cmake --build build && ./build/vetted_example
```

To run the tests, in C++20 and then in C++23:

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build
cmake -S . -B build-23 -DCMAKE_CXX_STANDARD=23 && cmake --build build-23 && ctest --test-dir build-23
```

The tests build with strict warnings and `-Werror`. One test builds with
`-fno-exceptions`.

To watch the compiler reject a bad constant:

```sh
cmake -S . -B build-demo -DDEMO_COMPILE_ERROR=ON && cmake --build build-demo
```

| Path | What is in it |
|---|---|
| `include/vetted.hpp` | The whole library. Everything is in `namespace vetted`. |
| `examples/domain.hpp` | The example's types: `Quantity`, `ChunkSize`, `ShippingDays`, ... one line each, plus structs of them |
| `examples/main.cc` | The call chain before and after, the parsing boundary, and the demo |
| `tests/` | The tests: messages, readable rules, text, pointers and parsing, the version, past bugs, a program of two files, builds with `-fno-exceptions` and `-ffast-math`, limits in the wrong order, and the install |
| `docs/` | Rules in depth, a schema from the rules, validated types in structs, JSON, the safety and performance notes, and how to make a release |
| `packaging/`, `conanfile.py` | The vcpkg port and the Conan recipe |
| `CHANGELOG.md` | The changes in each release |

## FAQ

### Why not write a class with an explicit constructor by hand?

You can. This library generates that class for you. The difference is the
cost per type and how types relate. A hand-written type is 10 to 15 lines.
Here it is one `using` line. A check like `AtMost<1000>` is a value you can
reuse in any type, apply to every element with `Each`, and combine with
`AllOf`, `AnyOf` and `Not`. Refinement is decided by comparing rule lists,
not by a declared parent class, so `Quantity::With<A, B>` converts to both
`Quantity::With<A>` and `Quantity::With<B>` with no extra code. Narrowing
runs only the rules the source type did not prove. The build-time failure
and the error message are written once, in the library, not once per class.

### Can I change a validated value after I make it?

Only by assignment from another value of the same type. There are no
setters, and `get()` returns a const reference. `q = Quantity{5}` compiles
and runs the rules. `q = 5` and `q = q + 1` do not compile, because a plain
`int` cannot become a `Quantity` without a visible constructor call.

A move can also change the object it moves from. Do not read a validated string,
container or smart pointer after `std::move`. See
[docs/safety-and-performance.md](docs/safety-and-performance.md#a-moved-from-value-carries-no-proof).

### Why does `Quantity q = 5;` not compile?

The constructor is `explicit`. Copy-initialization from a raw value would
hide the check. Write `Quantity q{5};` or `Quantity q = Quantity{5};`. Both
run the rules. A `constexpr` version runs them at build time.

### Does it work with strings, vectors, structs and pointers?

Yes. `Validated<T>` accepts any `T`. The container rules cover anything with
a `size()` that you can iterate. The text rules cover anything that converts
to `std::string_view`, and `std::u8string`. For a struct, write a rule that reads the whole
struct. For a pointer, put `NotNull` first. The example has one of each.

With `NotNull` in the list, also as `Named<NotNull, "an account">`, `->` and `*` reach
the object that the pointer points to, for a smart pointer too. To take a
`std::unique_ptr` back out, move it: `std::move(owner).take()`.

```cpp
using Owner = Validated<std::unique_ptr<Account>, NotNull>;
Owner owner{std::make_unique<Account>()};
owner->balance;                                            // no null check
std::unique_ptr<Account> account = std::move(owner).take();
```

A `std::function` can have the rule `NotNull` too. Call it with `get()`:

```cpp
using Callback = Validated<std::function<void(int)>, NotNull>;
void on_change(const Callback& callback) { callback.get()(5); }   // never empty
```

`callback(5)` does not compile. If it did, `std::function<void(int)> f{callback}` would
hold a `Callback` that holds the function, and not a copy of the function. For a pointer to a
function, `callback(5)` compiles, but not with GCC 11 and 12. `callback.get()(5)` always does.

### Does it copy or move the value in?

The constructor, `try_from` and `check` take `T` by value and move it, so an
argument that you move in is not copied. `Comment c{std::move(text)}` leaves
`text` empty. A conversion between two `Validated` types does the same. A `T` that
cannot be copied works, such as `Validated<std::unique_ptr<int>, NotNull>`.

A `Validated<std::string, ...>` also takes a `std::string_view`, and copies the
text: `Comment::try_from(line.substr(0, 20))`. A `Validated<std::wstring, ...>` takes a
`std::wstring_view`.

### Is there a default constructor?

No. A default value would have to pass the rules, and the library cannot
know one. `std::vector<Quantity>` works, because `push_back` and
`emplace_back` do not need one. A plain array `Quantity arr[3]` does not
compile. For "not set yet", use `std::optional<Quantity>`.

### Does it work as a map key, or with `std::sort`?

Yes, if `T` does. A number compares through its conversion to `T`. A string, a
vector or another class compares with a `Validated` of the same `T`, and with
anything that `T` compares with: `name == "ann"`. `std::unordered_map` works
too, because a `Validated` hashes as its `T` does.

### Does a validated container work like a container?

To read it, yes: `for (int score : scores)`, `scores[0]`, `scores.size()`, and
a call to a function that takes a `std::span<const int>`. For the other
members, use `->`: `name->substr(0, 3)`. Text joins with `+`, and the result is
a plain string: `name + "!"`.

If a function has one overload for `const std::vector<int>&` and one for a
`std::span`, the call is ambiguous. Pass `scores.get()`.

You cannot change an element, because the new value can break a rule. Take the
value out, change it, and check it again. For the same reason, a `std::span<int>`
has only `size()` and `empty()`. Use a `std::span<const int>`, or write through
`get()`. A type with the rule `Secret` has none of this. Use `get()`.

### Can I read one from JSON?

Yes. [docs/json.md](docs/json.md) has an adapter for nlohmann/json that covers
every `Validated` type, and shows how to report all the bad fields at one time.

### Can I print one?

Yes, with `<<` and with `std::format`, as its `T` prints:
`std::format("{:>5}", quantity)`. A type with the rule `Secret` does not
compile with either one. Write `password.get()` if you must print it.

For the {fmt} library and spdlog, pass `name.get()`, or add this formatter. It covers every
`Validated` type, but none with the rule `Secret`:

```cpp
#include <fmt/format.h>
#include <vetted.hpp>

template <typename T, vetted::RuleFor<T>... Rules, typename Char>
    requires (!vetted::detail::has_secret<vetted::Validated<T, Rules...>>)
struct fmt::formatter<vetted::Validated<T, Rules...>, Char> : fmt::formatter<T, Char> {
    auto format(const vetted::Validated<T, Rules...>& value, auto& context) const {
        return fmt::formatter<T, Char>::format(value.get(), context);
    }
};
```

If you include `<fmt/ranges.h>`, add this too. Without it, the formatter for ranges in
{fmt} also takes a validated container or text, and the two are ambiguous:

```cpp
template <typename T, vetted::RuleFor<T>... Rules, typename Char>
struct fmt::range_format_kind<vetted::Validated<T, Rules...>, Char>
    : std::integral_constant<fmt::range_format, fmt::range_format::disabled> {};
```

### Does it work with GoogleTest?

Yes. `EXPECT_EQ(quantity, 5)` and `EXPECT_EQ(name, "ann")` compile and print the
value. For a container, pass `scores.get()`, also to a matcher:

```cpp
EXPECT_THAT(scores.get(), testing::ElementsAre(90, 75));
```

Without `get()`, `ElementsAre` and `Each` do not compile, because GoogleTest reads
`value_type` as the type of an element, and here it is `T`. Catch2 and doctest work
too.

### Can I read a command line option with CLI11?

Yes, with a function. `add_option` alone needs a default constructor and `>>`:

```cpp
Port port{8080};
app.add_option_function<std::string>("--port", [&](const std::string& text) {
    if (auto reason = Port::parse_violation(text)) throw CLI::ValidationError("--port", *reason);
    port = *Port::parse(text);
});
// --port 0 gives: --port: value 0: expected a port number 1..65535
```

### Does it work with C++20 modules?

Yes, as a header. In a module of your own, put the `#include` after `module;` and
export your types:

```cpp
module;
#include <string>
#include <vetted.hpp>
export module shop;

export using Quantity = vetted::Validated<int, vetted::Positive, vetted::AtMost<1000>>;
export using Name     = vetted::Validated<std::string, vetted::NonEmpty>;

export namespace vetted {   // for name == "ann", name < other and name + "!"
using vetted::operator==;
using vetted::operator<=>;
using vetted::operator+;
}
```

In a file that imports `shop`, put each `#include` before the `import`. GCC 15
needs that. `import "vetted.hpp";` works too, if your build makes a header unit of
it. There is no module `vetted`.

### Can I pass a validated string to a function that takes a `std::string_view`?

Yes. A `Validated<std::string, ...>` converts to `const std::string&` and to
`std::string_view`, with no copy. If a function has an overload for each one,
the call is ambiguous. Pass `name.get()`. A `std::wstring` converts to a `std::wstring_view`
in the same way, and a `std::u8string` to a `std::u8string_view`.

A `std::filesystem::path` takes text through a template, and a template does not
see a conversion. So write `directory / name.get()`. A `std::ifstream` takes `name`
as it is.

### Can two versions be in one program?

Yes, from 0.7.0. A library that you use can have its own copy of `vetted.hpp`, and
each part of the program then runs the rules that it was built with. The version
is in the name of each type, so a type from one version is not the type from
another. If you pass one to a library that was built with another version, the
linker says "undefined reference". Build both with the same version.

### Does a macro break it?

Not `min` and `max` from `<windows.h>`, and not `check` from Unreal Engine. With a
macro `check`, write `(Quantity::check)(v)`. The parentheses turn the macro off.

### Can I build with exceptions disabled?

Yes, if you use only the functions that do not throw, such as `try_from`,
`parse`, `check` and `violation`. The throwing constructor contains a `throw`,
and the compiler rejects it under `-fno-exceptions` only when you use it. So write a
constant as `constexpr Quantity limit = *Quantity::try_from(500);`. A bad one stops the
build too. The tests build one file with `-fno-exceptions` to keep this true.

### Which compilers does it work with?

| Compiler | Version |
|---|---|
| GCC | 11 or later |
| Clang | 18 or later |
| Apple Clang | Xcode 26 |
| MSVC | Visual Studio 2022 17.6 or later. Its `clang-cl` works too. |

CI runs the tests with all four, in C++20 and in C++23. Clang 16 and 17 work too, but
they do not take a floating-point number as a template argument. So `AtMost<2.5>` does
not compile there. Use `AtMostVar<limit>`.

### Does it need C++20?

Yes. It uses concepts, `auto` parameters, string literals as template
parameters, and `std::is_constant_evaluated`. There is no C++17 build.
In C++23, `check` returns a `std::expected`.

### How do I write my own rule?

A struct with a `static constexpr bool passes(auto v)` and a
`static std::string requirement()`. That is all. See
[How it works](#how-it-works) and [docs/rules.md](docs/rules.md).

### Can a rule check against a value that changes at runtime?

Yes. Each rule with a parameter has a `Var` form that takes a reference to a
variable: `AtMostVar<max_gain>` instead of `AtMost<1000>`. The rule reads the
variable when a value is built. A value built earlier is not re-checked when
the variable changes. See
[docs/rules.md](docs/rules.md#rules-against-a-variable).

### What if two rules contradict each other?

The type compiles, and nothing passes. `Validated<int, Positive, AtMost<0>>`
rejects every value. The library finds only limits in the wrong order in one rule:
`Between<100, 0>` and `SizeBetween<10, 5>` do not compile. So test each type with
at least one value that passes.

### What does it cost at runtime?

Nothing on the read side. The wrapper is the same size as `T` and passes in
registers. The rules run once, on the way in. See
[docs/safety-and-performance.md](docs/safety-and-performance.md).

## License

MIT. See [LICENSE](LICENSE).
