# Writing and combining rules

The snippets below assume `using namespace vetted;`, as the example code does. Some of them
show a rule that the header has already, such as `AtMost`. Give your own rule another name.
With the same one, the name is ambiguous, and GCC says only `template argument 2 is invalid`.

A rule is a struct with two static functions. `passes` returns whether a
value passes. `requirement` returns the condition for the error message.
`requirement` returns the bare condition ("a power of two", "<= 1000").
`Validated` adds "expected" when it builds the message, so combinators can
nest without repeated wording. It can return a `std::string`, a `const char*` or a
`std::string_view`.

```cpp
struct PowerOfTwo {
    static constexpr bool passes(auto v) { return v > 0 && (v & (v - 1)) == 0; }
    static std::string requirement() { return "a power of two"; }
};
```

This one accepts any type at the `using` line, and `Validated<std::string, PowerOfTwo>`
is an error only when you make a value. To stop at the `using` line, say what the
type must have: `passes(std::integral auto v)`.

A parameter with a type of its own must hold every number of the `T`. `passes(int n)`
does not compile for a `double`, an `int64_t` or an `unsigned`, because C++ would change
the number before the call. The same applies to the function of a `Satisfies`. A character
can go to a function that takes an `unsigned char`, as those in `<cctype>` do. The library
can check this only if there is one function with one parameter, and not if `passes` has
overloads or a default argument. Some compilers, such as Clang, also check overloads if
their `requires` clauses leave only one.

A rule can take parameters. Give each parameter as a `static constexpr`
member, so code can read it (see [Reading the rules of a type](#reading-the-rules-of-a-type)):

```cpp
template <auto Max>
struct AtMost {
    static constexpr auto max = Max;
    static constexpr bool passes(auto v) { return detail::at_most(v, Max); }
    static std::string requirement() { return "<= " + detail::to_text(Max); }
};
```

`v` and `Max` can have different types. With the built-in operators,
`-1 >= sizeof(Header)` is true, because -1 converts to a large unsigned
number. And `0.8f <= 0.8` is false, because the nearest `float` to 0.8 is a little
more. The rules in the toolbox round a floating-point bound to the type of a
floating-point `v`, and compare all other numbers by value. So a `float` of
2147483648 is not `<= 2147483647`. They use `detail::at_least`, `at_most`,
`less_than`, `greater_than` and `equal`. Use those in a rule of your own that
takes a parameter.

Some types keep the operators of C++. One is a `std::optional`: an empty one is less than any
number, so `AtMost<5>` accepts it. And a `std::optional<int16_t>` cuts 70000 before the
library sees it. Write `std::optional<Validated<int16_t, AtMost<5>>>`. Another is an
`__int128` with `-std=c++20`. Use `-std=gnu++20`, so the compiler knows that it is an integer.

## Chaining rules

List rules. They run in order and stop at the first failure:

```cpp
using ChunkSize = Validated<int32_t, PowerOfTwo, AtMost<65536>>;
```

Or bundle them into a new rule, so the intent has a name. This one does the same as the
`Between` of the header:

```cpp
template <auto Lo, auto Hi>
using InRange = AllOf<AtLeast<Lo>, AtMost<Hi>>;

using Percent = Validated<int, InRange<0, 100>>;
```

`AllOf`, `AnyOf` and `Not` nest to any depth, so an odd business rule still
reads as one line:

```cpp
// a floor in a building with no floor 0 and no floor 13
using Floor  = Validated<int, Between<-2, 50>, NotIn<0, 13>>;

// a coupon: a multiple of 5 percent up to 50, or exactly 100 (free)
using Coupon = Validated<int, AnyOf<AllOf<MultipleOf<5>, AtMost<50>>, In<100>>>;
```

A nested combinator builds its message from its parts. `Coupon{7}` says
"expected a multiple of 5 and <= 50, or one of {100}". Parentheses show what
belongs together: "expected not (>= 0 and <= 10)". Wrap it in `Named` to keep the
check and replace the message:

```cpp
using Coupon = Validated<int, Named<AnyOf<AllOf<MultipleOf<5>, AtMost<50>>, In<100>>,
                                    "a multiple of 5 up to 50, or exactly 100">>;
```

## Refining a type

`With` adds rules to an existing type without a repeat of the rules it has:

```cpp
using Quantity     = Validated<int16_t, Positive, AtMost<1000>>;
using GiftQuantity = Quantity::With<AtMost<5>>;
// the same as Validated<int16_t, Positive, AtMost<1000>, AtMost<5>>
```

Between two `Validated` types with the same `T`, the rule lists decide the
conversion:

- Widening is implicit and runs no check. Every `Quantity` rule is in the
  `GiftQuantity` list, so a `GiftQuantity` converts to a `Quantity`. A function
  that takes a `Quantity` accepts a `GiftQuantity`. If the source has the rule
  `Secret` and the target does not, the conversion is explicit.
- Narrowing is explicit, and runs only the rules the source did not prove.
  `GiftQuantity{quantity}` throws if `AtMost<5>` fails.
  `GiftQuantity::try_from(quantity)` returns `nullopt`.
  `GiftQuantity::check(quantity)` (C++23) and
  `GiftQuantity::violation(quantity)` give the message
  `value 250: expected <= 5`. None of them re-runs `Positive` or
  `AtMost<1000>`.

```cpp
void gift_wrap(GiftQuantity quantity) {
    reserve_stock(quantity);                          // takes a Quantity: implicit
}

if (auto gift = GiftQuantity::try_from(quantity)) {   // checks AtMost<5> only
    gift_wrap(*gift);
}
```

Rules are matched by type. `Between<0, 100>` and the pair `AtLeast<0>,
AtMost<100>` mean the same thing, but they are different types. So a
`Validated<int, AtLeast<0>, AtMost<100>>` does not widen to a
`Validated<int, Between<0, 100>>`. The order of rules does not affect
conversion.

### Types with a related T

The same applies in two cases where the `T` is not the same. The source must have
every rule of the target, and the rule `Secret` must not get lost:

- **A `std::string` to a `std::string_view`.** A `Validated<std::string, NonEmpty>`
  goes where a `Validated<std::string_view, NonEmpty>` is expected, with no copy.
  The view refers to the string, so do not keep it longer than the string. Clang
  warns about the simple cases. The other direction is explicit, because it copies
  the text. A `std::wstring`, a `std::u8string` and so on go to their own view in the same way.
- **A pointer to a pointer to `const` or to a base class.** This works for raw
  pointers, and for a `std::shared_ptr` or a `std::unique_ptr` (which must be
  moved). The target can have only the rules `NotNull`, `Secret` and `Tag`, or a
  `Named` with one of them, because another rule can give another answer for the
  converted pointer. Drop the other rules, or convert explicitly and run them again:
  `View::try_from(account)`. For a `std::unique_ptr`, take it out first:
  `View{std::move(account).take()}`.

Every other conversion is explicit, and runs all the rules of the target. That
includes an `int16_t` to an `int`. If you write a rule for text, it must give the
same answer for a `std::string` and for a `std::string_view` with the same text.

A validated string and a validated `std::string_view` also compare with each other.

## Combining types

`Both`, `Common` and `Either` make a type out of two or more types with the
same `T`. Each is named by what a value has to do:

```cpp
using Quantity      = Validated<int16_t, Positive, AtMost<1000>>;
using GiftQuantity  = Quantity::With<AtMost<5>>;
using PairQuantity  = Quantity::With<Even>;

using GiftPair      = Both<GiftQuantity, PairQuantity>;
// Validated<int16_t, Positive, AtMost<1000>, AtMost<5>, Even>

using AnyQuantity   = Common<GiftQuantity, PairQuantity>;
// Validated<int16_t, Positive, AtMost<1000>>, the same type as Quantity

using PromoQuantity = Either<GiftQuantity, PairQuantity>;
// Validated<int16_t, AnyOf<AllOf<Positive, AtMost<1000>, AtMost<5>>,
//                          AllOf<Positive, AtMost<1000>, Even>>>
```

- `Both` keeps every rule of every type, in order of first appearance, with
  duplicates removed. The result is narrower than each input, so it widens
  to each one with no check. A `GiftPair` goes wherever a `GiftQuantity`, a
  `PairQuantity` or a `Quantity` goes.
- `Common` keeps only the rules every type has, in the order of the first
  type. The result is wider than each input, so each one widens to it with no
  check. `Common<GiftQuantity, PairQuantity>` is `Quantity` exactly.
- `Either` makes one `AnyOf` rule from the full rule lists. A value passes
  if it passes all the rules of at least one type.

All three take any number of types, and all rules are matched by type, as
for widening.

One limit: `Either` makes a new rule type, so a `GiftQuantity` does not
widen to a `PromoQuantity` by itself, even though it should in principle.
Write `PromoQuantity{gift}` or `PromoQuantity::try_from(gift)`, which
re-runs the check. `Both` and `Common` have no such gap.

## Rules over containers and text

`Validated<T>` is not limited to numbers. The container rules work for any
`T` with a `size()` that you can iterate. The text rules work for any `T`
that converts to `std::string_view`:

```cpp
using Attachment = Validated<std::vector<uint8_t>, NonEmpty, SizeAtMost<1024>>;
using Scores     = Validated<std::vector<int16_t>, NonEmpty, Each<Between<0, 100>>>;
using Milestones = Validated<std::vector<Percent>, NonEmpty, Sorted, Unique>;
using Username   = Validated<std::string_view, SizeBetween<3, 16>,
                                               OnlyChars<"abcdefghijklmnopqrstuvwxyz0123456789_">>;
using ServerAddress = Validated<std::string_view, IpAddress>;   // IPv4 or IPv6

Scores scores{{90, 75}};   // two pairs of braces: the inner one is the list
```

`Each<R>` takes a rule type, so the whole toolbox applies to elements. The
elements can be validated types themselves, as in `Milestones`. Each
`Percent` passed its own rules, and the list rule adds an order.

The text rules also run at compile time, so a malformed constant address or
URL fails the build:

```cpp
constexpr ServerAddress loopback{"::1"};      // fine
constexpr ServerAddress oops{"2001:db8:::1"}; // error, with AnyOf<Ipv4Address, Ipv6Address> in it
```

`ReadsAs` does so only for an integer, and only from C++23 on.

`Hostname`, `Ipv4Address`, `Ipv6Address`, `EmailAddress`, `Url`, `MacAddress`
and `Uuid` check the shape of the text and nothing more. They do not resolve
names and do not cover every corner of the RFCs. `EmailAddress` accepts
`local@domain` with the characters RFC 5322 allows unquoted, and a domain with
at least one dot. It rejects quoted local parts and IP-literal domains, which
almost nothing uses. `Url` accepts a scheme, a colon and at least one more
character, all in ASCII and with no whitespace. Other characters must be encoded, as
in `https://example.org/caf%C3%A9` and `https://xn--mnchen-3ya.de/`. For `http` and
`https` there must be a host, which can be any text. If you need a full parser, write a rule around one. `passes` can
call anything.

`Hostname` does not accept an IP address. For a field that can have either, write
`AnyOf<Hostname, IpAddress>`. If the last label of a name is a number, `Hostname`
rejects it, so `192.168.1.999` fails both rules. Browsers read such a name as an
IPv4 address too.

For a `Validated<const char*, ...>`, put `NotNull` first, so the text rules never
read through a null pointer. A `Validated<std::string, ...>` or a
`Validated<std::string_view, ...>` checks this by itself.

`In` and `InVar` compare a `const char*` with a list of `const char*` as text, so each of them
needs a `'\0'` at its end. The other rules, such as `Sorted`, `Unique` and `AtMostVar`, compare
two C strings as C++ does: by address. So does `InVar` with a list of arrays, such as
`char names[][6]`. For text, use a `std::string_view`.

## Characters and bytes

`size()` of a `std::string` is its number of bytes, and in UTF-8 many characters have more
than one. So `SizeAtMost<5>` rejects `"日本"`, which has 6 bytes. To limit what a person
types, count characters:

```cpp
using City = Validated<std::string, Utf8, CharactersBetween<1, 40>>;

City::try_from("Zürich");         // 6 characters, 7 bytes
auto reason = City::violation("");  // "value "": expected >= 1 character and <= 40 characters"
```

- **A character is a Unicode code point.** `maxLength` in a JSON Schema and `VARCHAR(40)`
  in PostgreSQL and MySQL count these too. What a person sees as one character can have
  more of them: a flag has 2, and an `é` can be an `e` and an accent.
- **A code point has at most 4 bytes.** So a text that passes `CharactersAtMost<40>` has at
  most 160.
- **A byte that is not part of well-formed UTF-8 counts as one character.** So bad text
  cannot get under a limit. Put `Utf8` first to reject it.

The text rules read a `std::u8string` and a `std::u8string_view` in the same way, and the
text of a rule can be a `u8` literal: `Validated<std::u8string, OnlyChars<u8"äöüß">>`. A message
is a `std::string` with that text in UTF-8. `parse` does not take these types. No text rule
reads a `std::wstring` or a `std::u16string`. For those, use the size rules, `Each` or
`Satisfies`: `Validated<std::wstring, Each<Between<L'a', L'z'>>>`.

For a buffer or a packet with a fixed size, use the size rules. `OnlyChars` compares
characters too, so `OnlyChars<"äöüß">` works. With MSVC, add the flag `/utf-8`, so that the
text in your code is UTF-8.

## A regular expression

There is no rule for a pattern. Use `Satisfies` with a function:

```cpp
inline bool is_order_code(std::string_view text) {
    static const std::regex pattern("[A-Z]{3}-[0-9]{4}");
    return text.size() <= 100 && std::regex_match(text.begin(), text.end(), pattern);
}
using OrderCode = Validated<std::string, Satisfies<is_order_code, "a code such as ABC-1234">>;

auto reason = OrderCode::violation("abc");   // "value "abc": expected a code such as ABC-1234"
```

Test the size in the function, before the match. A `std::regex` can use up the stack on a
long text, and that ends the program. A rule such as `SizeAtMost<100>` in front of it is
not enough, because `violations` runs each rule, also after one that fails.

A `std::regex` does not run at compile time. So a `constexpr` value of such a type does
not compile, but a `const` one does.

## Time limits

A `std::chrono` duration cannot be a template argument, so `AtMost<5s>` does not
compile. Neither does `Positive`, which compares with the number 0. Put each limit
in a variable, and use the `Var` rules of the next section. If the variable is
`inline constexpr`, the rule still runs at compile time:

```cpp
using namespace std::chrono_literals;
inline constexpr std::chrono::milliseconds no_wait  = 0ms;
inline constexpr std::chrono::milliseconds max_wait = 5s;

using Timeout = Validated<std::chrono::milliseconds, GreaterThanVar<no_wait>, AtMostVar<max_wait>>;

constexpr Timeout connect_timeout{2s};              // the compiler checks it
auto reason = Timeout::violation(6s);               // "value 6000ms: expected <= 5000ms"
std::this_thread::sleep_for(connect_timeout.get());
```

The functions and operators of `std::chrono` are templates, and templates do not
see through a conversion. So give them `get()`.

## Rules against a variable

The rules above take their bound as a constant. Each rule with a parameter
also has a `Var` form. It takes a reference to a variable, so the bound can
change while the program runs:

```cpp
inline std::atomic<int16_t> stock_on_hand{250};     // the warehouse thread updates this
inline std::vector<int32_t> shipping_options{1, 2, 5};
inline std::string          sku_prefix = "SKU-";

using InStockQuantity = Quantity::With<AtMostVar<stock_on_hand>>;
using CustomShipping  = Validated<int32_t, InVar<shipping_options>>;
using Sku             = Validated<std::string_view, StartsWithVar<sku_prefix>>;
```

The variable must have static storage duration: a namespace-scope variable
(`inline` or `extern` in a header) or a static data member. The value rules
and size rules take a number. `InVar` and `NotInVar` take a container of
allowed values. The text rules take anything that converts to
`std::string_view`. A `std::atomic` works everywhere a number does. The rule
reads it with `load()`.

`InVar` takes a `std::map` or a `std::unordered_map` too. The value must then be one of its
keys: `Validated<std::string, InVar<prices>>` is the name of something that has a price.

`InVar` finds the value in a set or a map by its key, if the
keys have the type `T`. It reads any other container from the start, so use a
set for a list with thousands of values, but not one of `const char*`. The message shows the first 500 bytes of a
long list, and then the number of values: `one of {1 2 3 ... (100000 values)}`.

Things to know:

- **The check runs once, when the value is built.** A value built before the
  variable changed is not re-checked. The type proves "passed the bound in
  force at construction", not "passes the bound now". If the second matters,
  run `try_from` on the raw value again when the variable changes.
- **The rule reads the variable with no lock.** If another thread writes it,
  make it a `std::atomic`. The message reads the variable again, after the check. So
  if the limit changes between the two, the message has the new limit:
  `value 5: expected <= 10`.
- **A rule bound to a mutable variable does not run at compile time**, because
  the answer is not known at compile time. `constexpr InStockQuantity x{1};`
  fails the build. The other rules on the same type still run at compile
  time. A `Var` rule bound to an `inline constexpr` variable runs at compile
  time as usual.
- **Refinement and widening work as for any rule.** `AtMostVar<stock_on_hand>`
  is one type wherever it is spelled, so `InStockQuantity` widens to
  `Quantity` with no check.
- **A schema generator cannot read the bound.** The bound is not a
  constant, so a `Var` rule gives no `static constexpr` member. Code that
  walks the rules of a type (see [schema.md](schema.md)) finds nothing to
  read in it. If the bound must appear in a schema, write it there yourself.

To write your own, take the variable as a reference template parameter and
read it with `detail::current`, which calls `load()` on an atomic. Print the
bound with `detail::to_text`, so a floating-point bound prints as the toolbox
prints it:

```cpp
template <auto& Limit>
struct AtMostVar {
    static constexpr bool passes(auto v) { return detail::at_most(v, detail::current(Limit)); }
    static std::string requirement() { return "<= " + detail::to_text(detail::current(Limit)); }
};
```

## Reading the rules of a type

A program that needs the numbers of a type, for a JSON Schema or a slider, must read
the bounds as values, not as the text of `requirement()`. Each rule with a
parameter gives it as a `static constexpr` member:

| Rule | Members |
|---|---|
| `AtLeast<N>` | `min` |
| `AtMost<N>` | `max` |
| `Between<Lo, Hi>` | `min`, `max` |
| `GreaterThan<N>`, `LessThan<N>` | `bound` |
| `MultipleOf<N>`, `Aligned<N>` | `divisor` |
| `FitsInBits<N>` | `bits` (a `std::size_t`) |
| `OnlyBits<Mask>`, `HasBits<Mask>` | `mask` |
| `In<a, b, c>`, `NotIn<a, b, c>` | `values`: a `std::array`. The values must all have one type. |
| `SizeIs<N>` | `size` (a `std::size_t`) |
| `SizeAtLeast<N>` | `min` (a `std::size_t`) |
| `SizeAtMost<N>` | `max` (a `std::size_t`) |
| `CharactersIs<N>` | `count` (a `std::size_t`) |
| `CharactersAtLeast<N>` | `min` (a `std::size_t`) |
| `CharactersAtMost<N>` | `max` (a `std::size_t`) |
| `StartsWith<"...">` | `prefix` (a `std::string_view`) |
| `EndsWith<"...">` | `suffix` |
| `Contains<"...">` | `part` |
| `OnlyChars<"...">` | `chars` |
| `InText<"a", "b">` | `values`: a `std::array` of `std::string_view` |
| `ReadsAs<T, Base>` | `base` (an `int`) |
| `Tag<"text">` | `name` (a `std::string_view`) |
| `Named<R, "text">`, `Satisfies<f, "text">` | `description` (a `std::string_view`) |

The value members have the type of the template argument:
`AtMost<1000>::max` is an `int`, and `AtMost<2.5>::max` is a `double`. The
names say what a value means, not which rule gave it. `min` is a lower bound
for `AtLeast`, a lower size for `SizeAtLeast`, and a lower number of characters for
`CharactersAtLeast`. So look at the rule and not only at the name of its member.

A `Validated<T, Rules...>` gives `value_type` (`T`) and `rules`
(`std::tuple<Rules...>`). See [schema.md](schema.md) for code that visits
the rules.

For text that a person reads, `Quantity::requirement()` gives the requirements of all its
rules: `> 0 and <= 1000`. They are the same as in the messages, so a `Named` gives its own
text. A type with no rules gives an empty text. The text does not have the rules `Secret` and
`Tag`, if they are not inside another rule, and it says nothing about the range of `T`. With a
`Var` rule, it has the value that the variable has at the call.

`Between` and `NotIn` are aliases, so `Between<0, 100>` is the same type as
`AllOf<AtLeast<0>, AtMost<100>>`. The header specializes
`AllOf<AtLeast<Lo>, AtMost<Hi>>` and `Not<In<...>>` to add the members. They
check and print the same as the general templates. To read a combinator such
as `SizeBetween`, match its template arguments with a partial specialization,
as the walker in [schema.md](schema.md) does for `AllOf`.

`NotIn<...>::values` holds the values that FAIL. Code that reads `values` as
the allowed set must skip `Not`. [schema.md](schema.md) shows a walker that
does.

The rules with no parameter (`Positive`, `Even`, `Hostname`, ...) and the
`Var` rules give no member. A `Var` rule has no constant to give. See
[Rules against a variable](#rules-against-a-variable).

## Rules over structs

`Validated<T>` works for any `T`, so a rule can look at several fields at
once. See [structs.md](structs.md) for `Slice`, whose rule checks that an
offset and a length fit inside a file together.

## Error codes and translated messages

A message is English text for a person. For a program, use
`for_each_violation`. It calls your function with each rule that fails, as an
object of the type of the rule. Overloads can then give a code or a text for
each one:

```cpp
std::string code(auto)            { return "invalid"; }   // any rule with no overload
std::string code(vetted::Positive) { return "not_positive"; }
template <auto Max>
std::string code(vetted::AtMost<Max>) { return "over_" + std::to_string(Max); }
template <typename U>
std::string code(vetted::FitsIn<U>) { return "out_of_range"; }

std::vector<std::string> codes;
Quantity::for_each_violation(5000, [&](auto rule) { codes.push_back(code(rule)); });
// {"over_1000"}
```

- **The rules are the same as for `violations`, in the same order.** So is the
  exception for `NotNull`. But the rule `Each` comes one time, and `violations` can
  have a message for each element.
- **Write an overload for `FitsIn`.** If `T` cannot represent a number of another
  type, the rule is `FitsIn<T>`, and no other rule runs. This is so even though
  `FitsIn` is not in your list. For an `enum class` it is `FitsIn` of the underlying
  type. In the same way, a null `const char*` gives
  `NotNull` if `T` is a class.
- **For a number that arrives as text, use `for_each_parse_violation`.** If the text is not a
  number, the rule is `ReadsAs<T>`, and no other rule runs. It is `FitsIn` if `T` cannot hold
  the number, or `ReadsAs` again for a floating-point `T`. For a null `const char*` it is
  `NotNull`:

  ```cpp
  template <typename T, int Base>
  std::string code(vetted::ReadsAs<T, Base>) { return "not_a_number"; }

  Quantity::for_each_parse_violation(text, [&](auto rule) { codes.push_back(code(rule)); });
  // "abc": {"not_a_number"}, "70000": {"out_of_range"}, "5000": {"over_1000"}
  ```
- **The compiler builds your function for every rule in the list**, and not only
  for the ones that fail. So `rule.max` in the lambda is an error if one of the
  rules has no `max`. Use overloads, or `if constexpr (requires { rule.max; })`.
- **Each rule in the list needs a default constructor**, because `rule` is an
  object. A struct with only static functions has one.
- **It makes no message.** It does not allocate, and it also works on a failing
  constant at compile time.
- **For `Each`, `Sorted` and `Unique`, the rule is about the whole container.** It does not
  say which element failed. The message of `violation` does.

## Error messages for other types

The error message prints the value when it is a number, and quotes it when it
is text (`std::string`, `std::string_view`, `std::u8string`, `std::wstring`) or a
`std::filesystem::path`. A `char` prints as a character, `'x'`,
a `bool` as `true` or `false`, and an `int8_t` or `uint8_t` as a number. An `enum class` prints as its
number, because C++20 cannot read the name of an enumerator. A `std::chrono`
duration prints with its unit: `value 6000ms: expected <= 5s`. A date prints if the
standard library has `std::format`: `value 1970-01-01: expected >= 2024-10-04`. For a
struct, a container or a pointer, the message says only "value".

To print a type of your own, write a function `describe_value` for it, in the
namespace of the type. The message starts with the text that it returns:

```cpp
namespace shop {

struct Size { int width, height; };

inline std::string describe_value(const Size& size) {
    return "size " + std::to_string(size.width) + "x" + std::to_string(size.height);
}

}  // namespace shop

constexpr bool is_wide(const shop::Size& size) { return size.width > size.height; }
using Banner = Validated<shop::Size, Satisfies<is_wide, "wider than high">>;

auto reason = Banner::violation(shop::Size{20, 30});   // "size 20x30: expected wider than high"
```

It works for an `enum class` too. In another namespace the library does not find
it, and gives no error. The library does not escape the text, so do not return
text from outside as it is. A type with the rule `Secret` does not call it.

Text can come from an attacker, so a message escapes control characters,
quotes and backslashes: a newline prints as `\n`, and an escape code as
`\x1B`. It also escapes the Unicode line separators (U+2028, U+2029) and the
characters that change the text direction, such as U+202E, because a log can show
text with those in another order. Other bytes above `0x7F` stay if the text is
well-formed UTF-8. Text over 100 bytes is cut, and its size follows:
`value "aaa..."... (5000 bytes)`. The text of a rule is escaped in the same way, as in
`starting with "a\n"`. It is not cut.

A `std::wstring`, a `std::u16string` and a `std::u32string` print in UTF-8. What is not a
character prints as U+FFFD. Such text is cut after the first 100 elements, and its `size()`
follows: `value "aaa..."... (size 5000)`. A `std::filesystem::path` prints as the text that
the system uses: a `std::string` or, on Windows, a `std::wstring`. So a message has
`"C:\\data"` for the path `C:\data`. In a limit or a list, these strings and paths are cut too.
A list of `const wchar_t*` prints as `(no text)`, so use a list of `std::wstring_view`.

`Secret` is a rule that always passes. The messages of a type that has it do
not show the value, and neither do the messages of a type that a value of it
converts to. `<<` and `std::format` do not compile for it. `get()` gives the
value. It hides the value and not the rules, so put a rule that holds a secret
in `Named`: `Named<InVar<api_keys>, "a known key">`. A limit, a text or an element of a list
whose own type has `Secret` prints as `(secret)`. All this applies to a type whose `T` is such a
type too, and to a struct that inherits from one. The base must be public, and the only
`Validated` base of the struct. A conversion of its own must be `const`.

A type with `Secret` does not convert by itself to a type without it, because
that one prints. Write `Text{password}` if you want that. It does convert to its
`T`, so a function that takes a `std::string` or a `std::string_view` accepts a
password. Do not log in such a function, or let it take the `Password` type.

`Secret` is only about messages. It does not wipe the memory of the value, and `==`
does not take the same time for each value. If you need these, use a `T` that wipes
its memory, and compare with the function of your crypto library, such as
`CRYPTO_memcmp` in OpenSSL.

GoogleTest, Catch2 and doctest do not show the value when a test fails. But
GoogleTest prints a struct with no `<<` as bytes, and so a `Password` in it too.
Give such a struct a `<<` of its own.

`Each` says which element failed, from 0:
`element 2: value 300: expected >= 0 and <= 100`. `violation` names the first one.
`violations` names each one, up to 10 for each list, and then gives the count:
`5000 elements fail: expected >= 0 and <= 100`. `Sorted` and `Unique` name one element,
the first that is out of place or comes again: `element 2: value 50: expected sorted`.
Inside `AllOf`, `AnyOf`, `Not` or `Named`, the message is about the whole container.

The values in a rule print the same way: `one of {0 2}` for
`In<Color::kRed, Color::kBlue>`, and `one of {"debug" "info"}` for an `InVar`
over a container of strings. Use `Named` to give the names of an enum, also if it has a
`describe_value`: `Named<In<Color::kRed, Color::kBlue>, "red or blue">`. A limit of a class
of your own prints with its `describe_value`. Without one, the message says
`<= (no text)`, so use `Named` there too.

A floating-point value prints with `std::format("{}", v)` when the standard
library defines `__cpp_lib_format`: `0.1` prints as `0.1`, and `1e9` as
`1e+09`. Otherwise it prints with `std::to_string` (`0.100000`). The same
applies to the numbers in each `requirement()`, the `Var` rules included.
Integers print the same either way. A rule of your own can call
`vetted::detail::to_text(v)` to print a value the same way. `<format>` adds
compile time to each file that includes the header.
