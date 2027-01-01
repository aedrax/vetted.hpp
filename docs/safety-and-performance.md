# Is it safer? Is it faster?

Safer, yes. You cannot pass a raw `int16_t` where a `Quantity` is expected,
so a missing check is a compile error, not a bug that ships. The rule lives
on one line, so a change from 1000 to 2000 updates every layer at once. A
function that takes a `Quantity` states its assumptions in its signature,
which makes it easier to review. Nothing converts a raw value to a `Quantity`
by itself, so every place a raw value becomes a trusted one is greppable.

Faster, a little, because there is less to do. This is the three-layer chain
compiled both ways at `-O2` on arm64:

| | Old way, per layer | Validated, per layer |
|---|---|---|
| Hot path | Range check, branch, tail call (6 instructions) | Sign-extend, tail call (2 instructions) |
| Cold path | An exception-throwing block in every function | None |
| Argument passing | `int16_t` in a register | `int16_t` in a register |

The wrapper is free. `Quantity` is the same size as `int16_t`, trivially
copyable and trivially destructible, so it passes in registers exactly like
the raw integer. A `constexpr Quantity` is checked at build time and emits no
code. The `requirement()` strings run only when a check fails. The success
path never touches them.

With MSVC, a function that returns a `Quantity` returns it in memory, and not in a
register, because the type has a constructor. That is one store and one load, and none if
the compiler inlines the call. An argument is in a register there too.

A correctly predicted branch is almost free on a modern CPU, so the gain per
call is small. It adds up in deep call chains and hot loops, not in code that
runs once. If the old code already validated only at the boundary, there is
nothing to remove. The reason to use this is safety. The speed is a side
effect.

## A conversion copies the value

A conversion from one `Validated` type to another runs no check if the rules
allow it, but it makes a new value. For a number that costs nothing. A string or
a vector is copied, also for a `const Name&` parameter:

```cpp
using Name      = Validated<std::string, NonEmpty>;
using ShortName = Name::With<SizeAtMost<20>>;

void greet(const Name& name);
greet(short_name);              // makes a Name: one copy of the string
greet(std::move(short_name));   // moves the string
```

If that matters, let the function take a `Validated<std::string_view, NonEmpty>`. It
accepts both types, and copies no text.

## A rule promises exactly what it says

An early version of the example had `FileOffset = Validated<int64_t, AtLeast<0>>`
and then computed `offset + length`. `INT64_MAX` is a valid `FileOffset` under
that rule, and the addition overflowed. The type never claimed the sum would
fit. The function assumed it.

The fix is one of two things. Make the type promise what the function needs
(`FileOffset` is now bounded by `INT64_MAX - kMaxChunkSize`). Or validate the
pair together (`Slice`, see [structs.md](structs.md)).

Arithmetic on a validated value gives a plain `T`. That is correct, because
`offset + length` is not a `FileOffset`. But it means the proof does not
survive math. Reading out is free. Only going in is guarded.

## A number of another type must be representable

`Quantity` holds an `int16_t`, but input often arrives as an `int`, a `long`
or a `double`. A plain conversion to `int16_t` turns 65537 into 1, and 1
passes every `Quantity` rule. So when `T` is an integer, the constructor,
`try_from`, `check` and `violation` run `FitsIn<T>` on a number of another
type before they convert it. A constant that is not representable fails the
build. The error of Clang has `rule_violated<FitsIn<short>>` in it, and the error of GCC 12
and later has `Rule = FitsIn<short int>`.

This covers integers, floating-point numbers, unscoped enums, and types that
convert to a number, such as `std::atomic<int>` and a `Validated` with another
`T`. A type with a conversion template decides for itself what it converts
to, so the library cannot see the number it held. A floating-point `T` rounds,
as any `double` does, and the rules read the result.

When `T` is `bool`, a pointer does not compile. C++ converts each pointer that is
not null to `true`, and so the text `"false"` too.

## Fast math removes the check for NaN

With `-ffast-math` or `-Ofast` the compiler assumes that no number is NaN or
infinity. So it removes each test for them, and `Finite` would accept both. The
header stops the build there. Add `-fno-finite-math-only` after `-ffast-math`, or
build the file that reads the input without it. With MSVC, the flag is `/fp:fast`. Use
`/fp:precise` for that file.

The same applies to the other rules. In such a build, `Between<0.0, 1.0>` alone can
accept NaN, and nothing warns. Put `Finite` first for each floating-point number
from outside, and the build tells you.

## What keeps the guarantee intact

- There is no default constructor and there are no setters. An assignment
  replaces the value with one that already passed the rules. A move, though,
  can leave the old object with a value that does not pass. See
  [A moved-from value carries no proof](#a-moved-from-value-carries-no-proof).
- If the copy of an element throws, an assignment can stop halfway. A `std::vector`
  then has some old elements and some new ones, and no rule ran on that mix. If your
  program goes on after such an exception, assign to that value again, and do not read it.
- The only way in is the `explicit` constructor, `try_from`, `check`, `parse`,
  `parse_check`, or implicit widening from a more refined type. The functions with
  `violation` in the name make no value. Widening is safe because the source type
  already ran every target rule. If someone adds an "unchecked" constructor
  for convenience, the whole thing turns back into a plain `int`.
- The type says "this number is in range" and nothing else. It is not memory
  safety or thread safety.
- A `Var` rule (`AtMostVar<limit>`) reads its variable when the value is
  built. The proof is "passed the bound in force at construction". A later
  change to the variable does not change existing values, and does not
  re-check them.

## A number inside another type can lose its value first

`Validated<int16_t, ...>` rejects 70000, because it sees the number before the
conversion. The library cannot see a number that a class of the standard library
converts:

```cpp
using Limit = Validated<std::optional<int16_t>, SmallOrNone>;   // a rule of your own

Limit::try_from(70000);   // the std::optional makes 4464 of it, and the rule sees 4464
```

The same applies to a `std::pair<int16_t, int>`, and to a `std::vector<int16_t>` that
you build from a list of `int`. Put the `Validated` inside:
`std::optional<Quantity>`, `std::vector<Quantity>`.

## A moved-from value carries no proof

A `Validated<T>` moves the way its `T` moves. The new object gets the value
and the proof. The old object keeps whatever `T` leaves behind, and no rule
runs on that:

```cpp
using Name = Validated<std::string, NonEmpty>;

Name a{std::string(64, 'x')};
Name b = std::move(a);   // b passed NonEmpty
a.get().empty();         // can be true: a no longer passes NonEmpty
```

The same applies to `Validated<std::shared_ptr<int>, NotNull>`, which is null
after a move, and to a struct that has such a member. So treat a moved-from
`Validated` like any other moved-from object: assign to it or destroy it, and
do not read it. The `bugprone-use-after-move` check in clang-tidy finds many
of these reads.

A trivially copyable `T` has no such state. A move of an `int`, a
`std::string_view` or a raw pointer is a copy, so the old object still passes.

The library does not turn the move into a copy. That would keep the old object
valid, but a move of a vector or a long string would then allocate.

## A view does not own what it proved

A `std::string_view`, a `std::span` and a pointer refer to data that another
object owns. The rules read that data once, when the value is built. If other
code changes the data later, the value can stop passing, and no rule runs
again:

```cpp
using Code = Validated<std::string_view, OnlyChars<"ABC">>;

std::string buffer = "ABC";
Code code{buffer};       // passes
buffer[0] = '!';         // code now reads "!BC"
```

The library cannot prevent this. If the data can change or go away while the
value is in use, validate a type that owns it, such as
`Validated<std::string, ...>`. A view is fine for a string literal, or for a
buffer that nothing changes while the value is in use.

So do not make one from a temporary. The text of `load()` is gone after this line:

```cpp
std::string load();

auto title = Validated<std::string_view, NonEmpty>::try_from(load());   // wrong: refers to nothing
auto name  = Validated<std::string, NonEmpty>::try_from(load());        // fine: owns the text
```

Clang 20 and later warn about the first one. GCC and MSVC do not.

A text rule reads a class of your own through its `operator std::string_view`. The object must
own that text. If the conversion makes a new text, in a view that owns it, the rule reads text
that is gone, and no compiler warns. Validate a `std::string` with that text.

A `std::span<int>` also lets its own holder change the elements, through `get()`.
Use a `std::span<const int>` if nobody has to write.

A rule that reads only the pointer, such as `NotNull`, still holds.

## A read does not copy, so keep the value alive

A `Validated<std::string, ...>` converts to a `const std::string&` that refers
to the string inside it, as `get()` does. A function that takes a
`const std::string&` and returns a view into it works as it does with a plain
string. The reference is good while the `Validated` is alive, so do not bind
one to a temporary:

```cpp
Name make_name();

std::string        a = make_name();   // fine: a copy
const std::string& b = make_name();   // wrong: the Name is gone after this line
```

`make_name().get()` is a reference too, so the same applies to it. That includes a
loop: `for (char c : make_name().get())` is wrong, and `for (char c : make_name())` is
fine. (In C++23, from GCC 15 and Clang 19 on, the first one is fine too.) Clang warns
about these by default, and GCC 13 and later warn with `-Wextra`. Numbers and pointers
convert by value, so they do not have this problem.
