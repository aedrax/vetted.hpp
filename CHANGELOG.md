# Changelog

The versions follow `project()` in `CMakeLists.txt`. Before 1.0, a minor
release can change the API.

GitHub has no tag for the versions before 0.5.0, for 0.6.1 and for 0.6.2. For
those, the date is the day `project()` changed to that version, and the list has
the changes up to the next version.

## 0.8.0 - 2027-01-01

### Changes that can break your code

- A pointer with `NotNull` inside a `Named` or an `AllOf`, or in every type of an `Either`,
  has `->` and `*`, as with a plain `NotNull`. Before, `->` reached the pointer itself. So
  for a smart pointer, write `owner.get().use_count()` and not `owner->use_count()`.
- The messages of `Sorted` and `Unique` say which element:
  `element 2: value 50: expected sorted` was `value: expected sorted`.
- A `bool` in a message prints as `true` or `false`: `value false: expected one of {true}`
  was `value 0: expected one of {1}`. A number that a `bool` cannot hold gives
  `value 2: expected 0 or 1`.
- A message shows the text of a `std::wstring`, a `std::u16string` or a `std::u32string`, in
  UTF-8: `value "warn": expected one of {"debug" "info"}` was
  `value: expected one of {(no text) (no text)}`. And it shows a `std::filesystem::path`:
  `value "app.tmol": expected an existing file` was `value: expected an existing file`. So such
  text can get into a log now. Give a type that must not show its value the rule `Secret`. That
  rule does not hide a list or a limit: put a rule with secret ones in `Named`.
- A `Validated` has the new member `requirement`. If a struct inherits from a `Validated` and
  from another class or a rule with that name, `Port::requirement()` is ambiguous. If a member
  function of the struct calls a function `requirement` of your own, write `::requirement(n)`. And
  code that looks for a `requirement()` to find a rule finds a `Validated` too: look for `passes`.
- `OnlyChars` and `OnlyCharsVar` with a character outside ASCII reject text that they
  accepted before, because they compare whole characters now. See "Fixed".
- A validated `std::wstring`, `std::u8string` or other string converts to its view, as a
  `std::string` does. So some code is now an error, as it is for a `std::string`. A call is
  ambiguous if one overload takes the string, or a validated one, and another one takes the view,
  a validated view or a `std::optional` of a view: pass `title.get()`. If both overloads take a
  validated type, name the one that you want: `show(Title{title})`. Do the same if one takes the
  view and the other one a `std::span`: `show(std::wstring_view{title})`. And a string does not
  take the value in braces: write `return title;` and not `return {title};`. A call with braces,
  `show({title})`, can also be ambiguous, or choose an overload for a list of views.
- A validated `std::wstring`, `std::u8string` or other string joins with `+` now, and the result
  is a plain string. So `title + L"!"` can take that `+` and not an `operator+` of your own.
- `passes` of a text rule takes a type of the header, and not a `std::string_view`. So a
  `bool (*)(std::string_view)` cannot point to `Hostname::passes`. Use a `std::function` or a
  lambda.
- A text rule cannot read a class of your own that converts to every type, or one that converts
  to a view that owns its text. The first is usually an error. For the second, the rule reads
  text that is gone, and no compiler warns. Give the rule a `std::string`. A class with a
  `const` `operator std::string_view` works as before.
- `In`, `NotIn`, `InVar` and `NotInVar` compare a `const char*` with a list of `const char*` as
  text. They compared the addresses, so a name from outside was never in the list. If the value
  is not in a `std::set<const char*>`, they read the whole set now. For a long list, use
  `std::string` for the value and for the set. This is so for a `char*` value and for the other
  character types too. Each pointer must be null, or point to text with a `'\0'` at its end. For
  a list of positions in a buffer, or of numbers such as `IDC_ARROW`, use `const void*`. The
  other rules, such as `Sorted`, `Unique` and `AtMostVar`, still compare addresses.
- `NotNull` does not take a `std::optional` or a `std::expected` of a pointer, or a class of your
  own with the same members. It accepted an empty one, because an empty one is not null. Write
  `std::optional<Validated<Account*, NotNull>>`.
- `try_from` does not compile with a rule that can change the value: one with
  `passes(std::string& text)`, or one with `passes(std::span<int> list)` for a
  `std::vector<int>`. The constructor did not before either. The rule could change the value
  after the other rules had run: write `passes(const std::string& text)`. With
  `passes(auto& v)`, the `v` is `const` now, so the rule cannot call a member function that is
  not `const`.
- The new rules (`ReadsAs`, and `CharactersIs`, `CharactersAtLeast`, `CharactersAtMost` and
  `CharactersBetween`, also with `Var`) can have the name of a rule of your own. With
  `using namespace vetted;` outside a namespace, that name is then ambiguous. GCC says only
  `template argument 2 is invalid`. Put your rule in a namespace of your own.
- Clang 20 and later warn if you make a validated `std::string_view` or `std::span` from a
  temporary `std::string` or list and keep it: `auto title = Title::try_from(load());`. It
  refers to text that is gone. A type with a `std::string` owns its text.

### Added

- `Satisfies` takes a member function or a data member of a class:
  `Satisfies<&Order::is_paid, "a paid order">`.
- `parse`, `parse_violation` and `parse_check` take a base for an integer:
  `Color::parse<16>("ff8800")`.
- `parse_violations` gives the message of every problem of a number in text.
  `for_each_parse_violation` gives the rules, for error codes.
- `Quantity::requirement()` gives the rules of a type as text, for `--help` or a hint in a form:
  `> 0 and <= 1000`.
- `ReadsAs<T>`, a rule for text that is a number and stays text:
  `AnyOf<InText<"auto">, ReadsAs<int>>`.
- `CharactersIs`, `CharactersAtLeast`, `CharactersAtMost` and `CharactersBetween` count the
  characters in UTF-8 text. The size rules count bytes. Each one has a `Var` form. See
  [docs/rules.md](docs/rules.md#characters-and-bytes).
- A validated `std::wstring`, `std::u8string`, `std::u16string` or `std::u32string` works like
  a `std::string` in three more ways: `Title::try_from(view)` takes its view, a
  `std::wstring_view` parameter takes it with no copy, and it joins with `+`.
- The text rules take a `std::u8string`, a `std::u8string_view` and a `const char8_t*`. Before,
  only `Utf8` took the first two. A message shows the text of a `std::u8string` and of a
  `std::u8string_view`. The text of a rule can be a `u8` literal:
  `StartsWith<u8"é">`.
- `InVar` and `NotInVar` take a `std::map` or a `std::unordered_map`, and compare with its keys.
- The CMake option `VETTED_INSTALL`. Set it to `OFF` if an install of your project must
  not have `vetted.hpp` in it.
- `Unique` takes one pass for a sorted list of numbers or text. It compared every pair.

### Fixed

- `violations` and `for_each_violation` read through a null pointer if the `NotNull` was
  inside a `Named` or an `AllOf`, and a rule after it reads the object. They stop there now.
- `NotIn` and `NotInVar` accepted a `const char*` with the text of a name in the list, if it
  was at another address. See above.
- `NotNull` with a `std::string_view` does not compile in C++20 either. It did, and the program
  could crash at the first value.
- A pointer with a `Named<NotNull, "text">` converts to a pointer to `const` or to a base
  class, as with a plain `NotNull`.
- A rule with a `requirement()` that returns a `const char*` compiles inside `Not`, `AnyOf`,
  `AllOf`, `Each` and `Either` too. It can also return a `std::string_view`.
- `OnlyChars` and `OnlyCharsVar` with a character outside ASCII compare whole characters.
  They compared bytes, so `OnlyChars<"é€">` accepted `Â`, and half of an `é`.
- GCC and Clang give no warning (`-Wshadow`) about the header if your program has a global
  variable with a name such as `text` or `prefix`.
- `InVar` and `NotInVar` with a plain array compile with MSVC:
  `inline constexpr int sizes[] = {38, 40, 42};`.
- GCC and Clang give no warning (`-Wsign-conversion`, `-Wdouble-promotion`) about the header if
  a rule passes a `char` to a function that takes an `unsigned char`, as those in `<cctype>` do,
  or a `float` to one that takes a `double`. A `char` for a `char32_t` or an `unsigned` gives no
  warning either. There `'\xE9'` becomes 4294967273, so take an `unsigned char`.
- The header includes `<cstdint>`. With GCC 13, an example with a `uint16_t` did not compile if
  your file did not include it.
- `FitsInBitsVar` takes a variable that converts to a number: a `Validated`, an enum without
  `class` or a `std::reference_wrapper`. The other `Var` rules did.

## 0.7.1 - 2026-12-31

### Added

- `parse`, `parse_violation` and `parse_check` read the number of an `enum class`:
  `KnownCarrier::parse("2")`.
- The README has a list of the compilers that work. The docs show a rule with a regular
  expression, and how to call a validated `std::function`.

### Fixed

- The header compiles with MSVC. 0.6.1, 0.6.2 and 0.7.0 did not: MSVC gave the error C2888.
  It gives no warning with `/W4` either, from Visual Studio 2022 17.6 on.
- GCC 16 gives no warning (`-Wsfinae-incomplete`) for a rule that comes later in the file
  than a type with it inside another rule: `Not<IsPrime>`.
- A message shows a `std::float16_t` and the other types in `<stdfloat>`:
  `value 2.5: expected <= 1`. It said only `value`.
- Without C++20, the first error says so: `vetted.hpp needs C++20`. Before, there were
  hundreds of errors, and none said that. MSVC uses C++14 if you do not add a flag.
- The error for the rule `Finite` with fast math also gives the flag for MSVC.
- GCC gives no warning (`-Wunused-but-set-variable`) for a type without rules that takes a
  type with some: `Validated<int>::violation(quantity)`.

## 0.7.0 - 2026-12-29

### Changes that can break your code

- A validated container or text is a range now. If a function of yours has an
  overload for ranges and one for any type, it takes the one for ranges.
- It also converts to a `std::span`. If a function has an overload for a
  `std::span`, and one for `const std::vector<int>&`, `const std::string&` or
  `std::string_view`, the call is now ambiguous. Pass `scores.get()`.
- The {fmt} library with `<fmt/ranges.h>` formats every range. If you made an
  `fmt::formatter` of your own for all `Validated` types, it is now ambiguous.
  Turn off the one for ranges:

  ```cpp
  template <typename T, vetted::RuleFor<T>... Rules>
  struct fmt::range_format_kind<vetted::Validated<T, Rules...>, char>
      : std::integral_constant<fmt::range_format, fmt::range_format::disabled> {};
  ```
- `Hostname` rejects text if its last label is a number. So it rejects every IPv4
  address, and a wrong one such as `192.168.1.999`. For a field that can have a
  name or an address, write `AnyOf<Hostname, IpAddress>`. `EmailAddress` rejects
  the same after the `@`.
- `Url` needs a host after `http:` and `https:`. `https://` alone passed before.
- The compiler warns if you ignore the result of `try_from`, `parse`, `check`,
  `violation` or `violations`. Such a line checks nothing.
- Clang warns about a reference from `get()` on a temporary, if you keep the
  reference. GCC did before.
- A validated `std::string` converts to a validated `std::string_view` with the same
  rules, and a validated `Account*` to a validated `const Account*`. If a function has an
  overload for that and one for a plain `std::string_view` or `const Account*`, the call is
  now ambiguous. Pass `name.get()`.
- A null `const char*` fails for every class that takes one, before the rules run. If
  null has a meaning for your class, make the object first: `try_from(Label(text))`.
- `parse` has an overload for a `const char*`. If a class of yours converts to a
  `const char*` and to a `std::string_view`, the call is now ambiguous. Pass one of the
  two: `Port::parse(std::string_view(text))`.
- If you have an `operator+` of your own for a validated `std::string`, the header now has
  one too, and the call can be ambiguous or take that one. It returns a `std::string`.
  Remove yours, or give it another name.
- A `char` in a message prints as a character: `value 'x'` was `value 120`.
- `violations` gives a message for each element that fails the rule `Each`, up to 10.
  It gave only the first one.
- The message of a rule made from other rules has parentheses where the text was not
  clear: `not (>= 0 and <= 10)` was `not >= 0 and <= 10`.
- A type with the rule `Secret` does not convert by itself to a type without it.
  It did in 0.6.1, and the other type printed the value. Write `Text{password}`.
- The rule `Finite` does not compile with `-ffast-math`, `-Ofast` or `/fp:fast` for
  a floating-point number. The compiler removes the check there, so NaN passed. Add
  `-fno-finite-math-only`, or build the file that reads the input without the flag.
- A type whose `T` is `bool` does not take a pointer. C++ converts each pointer that
  is not null to `true`, and so the text `"false"` too. Compare the text first:
  `std::string_view(text) == "true"`. It also does not take a class that converts
  both to a `bool` and to another number. (GCC still takes one that converts to an `int`.)
- A `float` compares with a `double` limit as a `float`. So `AtMost<0.8>` accepts
  `0.8f`, and `In<0.1>` accepts `0.1f`. In the same way, `GreaterThan<0.8>` and
  `NotIn<0.1>` now reject them.
- A whole number and a floating-point number compare by value. So
  `Validated<float, AtMost<INT_MAX>>` rejects 2147483648. Before, the limit was rounded
  up to it.
- `Between<100, 0>` and `SizeBetween<10, 5>` do not compile. No value passes them.
- A rule that does not fit `T` is an error at the `using` line, and not at the first
  use, if `T` is a number, text, or a `std::vector` or `std::array` of these:
  `Validated<std::string, Positive>`.
- A rule with a function that takes an `int` does not compile for a `double`, an
  `int64_t` or an `unsigned`. C++ changed the number before the call, so 4294967297 passed
  as a 1, and 100.9 as a 100. This applies to `Satisfies<f, "text">` and to a rule of your
  own, with one parameter and no overloads. Some compilers, such as Clang, also check
  overloads if their `requires` clauses leave only one. In the same way, a function that
  takes a `std::size_t` does not compile for an `int`, which can be -1, and one that takes
  a `double` does not compile for an `int64_t`, which can have more digits. Let the
  function take a type that holds every number of the `T`, or `auto`.
- Every type is in an inline namespace with the version: `vetted::v0_7_0`. Your
  code still writes `vetted::`. But a forward declaration of a type in
  `namespace vetted` no longer works, so include the header. A function that takes
  a `Validated` links only with code that has the same version.

### Added

- A validated container reads like its `T`: a range-based `for`, `[]`,
  `size()`, `empty()`, `data()`, and a call to a function that takes a
  `std::span`. A `std::span<int>` has only `size()` and `empty()`, because its
  elements can change. Validated text joins with `+`. A type with the rule `Secret`
  has none of these.
- `for_each_violation(v, visit)` calls `visit(rule)` for each rule that fails.
  Use it for error codes and translated messages.
- `parse_violation(text)` says why `parse` fails:
  `value "abc": expected a whole number`. In C++23, `parse_check(text)` gives the
  value or that message.
- A `Validated<std::string, ...>` takes a `std::string_view`, and copies the text.
- A `Validated<std::string, ...>` goes where a `Validated<std::string_view, ...>` with
  the same rules is expected, with no copy, and the two compare. In the same way, a
  `Validated<Account*, NotNull>` goes where a `Validated<const Account*, NotNull>` is
  expected. This works for a base class and for smart pointers too. See
  [docs/rules.md](docs/rules.md#types-with-a-related-t).
- An explicit conversion works for every two types whose values convert: a
  `Validated<std::string, ...>` to a `Validated<std::filesystem::path, ...>`. It runs
  the rules. It does not work for a `Validated<const char*, ...>`, which can be null.
- A type whose `T` is an `enum class` takes an integer: `KnownCarrier::try_from(raw)`.
  The integer must be representable in the underlying type. A cast makes 1 of 257 for a
  `uint8_t`.
- The rule `NotBlank` rejects text that is empty or has only spaces, tabs and
  newlines.
- The rule `Tag<"name">` makes two types with the same rules different, so a width
  cannot go where a height is expected.
- [docs/json.md](docs/json.md) shows how to read and write JSON, also for a struct
  with the macros of nlohmann/json.
- [docs/rules.md](docs/rules.md) shows how to write a time limit, and how to print
  a type of your own in the messages.
- A vcpkg port and a Conan recipe, for use from a checkout.

### Fixed

- The messages of a type with another `T` do not show a value that comes from a
  type with the rule `Secret`. Before, a `Validated<std::string_view, ...>` showed a
  secret `std::string`, and a `Validated<double, ...>` a secret `int`. The same applies
  to a secret text in `parse_violation` and `parse_check`, to a struct that inherits
  from a type with `Secret`, and to the text of a rule: an `InVar` over a list of
  `Password` printed the list, and a `StartsWithVar` a secret prefix.
- GoogleTest prints `(secret)` for a value of a type with the rule `Secret`. Before,
  a failed `EXPECT_EQ` printed the value.
- Two versions of the header in one program no longer mix. Before, a program with
  a library that had its own copy could run the rules of the wrong version, and
  nothing warned.
- A `float` can have the value of its limit: `Validated<float, AtMost<0.8>>` accepts
  0.8. Before, it said `value 0.8: expected <= 0.8`, because the limit is a `double`,
  and `0.8f` is a little more. The header also gives no warning now if one of the
  value and the limit is a whole number: `Validated<float, AtMost<1000>>`.
- A validated number in a list is checked as the number that it holds. Before,
  `Each<AtMost<0.8>>` rejected a `Validated<float>` of 0.8, and `Each<Finite>` over a
  list of `Validated<double>` compiled with `-ffast-math`.
- A null `const char*` fails. Before, `Port::parse(std::getenv("PORT"))` stopped
  the program if the variable was not set, and `try_from` of a string type threw. The
  same applies to a `std::filesystem::path`, to a class of your own that takes a
  `const char*`, and to wide text. For text, a `nullptr`, `NULL` or `0` in the code
  does not compile.
- A message escapes the Unicode line separators and the characters that change the
  text direction. Before, only control characters were escaped. It also escapes the
  text of the rules `StartsWith`, `EndsWith`, `Contains` and `OnlyChars`, and of
  their `Var` forms. Before, a newline in that text started a new line in a log.
- `InVar` finds the value in a `std::set` or a `std::unordered_set` by its key.
  Before, it read every element: more than 1 ms for 100,000 of them. The message
  of a long list is cut. Before, it had every value.
- `OnlyBits` works for a `std::byte`, a `std::filesystem::perms` and every other
  `enum class` with bit operators. A bit rule gives no warning if one of the value and
  the mask is signed.
- The size rules give no sign warning for a container with a signed `size()`, such as
  the ones of Qt. `NonEmpty` works for a container that has `size()` and no `empty()`,
  such as a `std::valarray`.
- Two values of a struct that inherits from a `Validated<std::string, ...>` compare with
  no warning. Before, both compilers said that the comparison is ambiguous.
- An explicit conversion from a `Validated<double, ...>` to a `Validated<float, ...>`
  gives no warning.
- `Utf8` does not compile for a `std::wstring` or a list of `int`. Before, it cut each
  element down to one byte. It does compile for a `const char*` now.
- The message of a rule compiles if its limit is a date or a class of your own. Before,
  only `try_from` did: `AtLeastVar<launch_day>`, `AtMost<Version{5}>`.
- The header compiles in C++23 after code that defines a macro `check`, such as
  Unreal Engine. There, write `(Quantity::check)(v)`.
- The example of `Satisfies` in the README had a lambda in the `using` line. In a
  header, such a type is a different one in each `.cc` file, and a function that
  takes it does not link. The example has a named function now. If you copied it,
  give your lambda a name too.

## 0.6.2 - 2026-12-29

### Fixed

- The header compiles after `<windows.h>`, which defines `min` and `max` as
  macros. 0.6.0 and 0.6.1 do not.
- A `Validated` type compares with `<`, sorts, and works as a key in `std::map`
  if its `T` is a class with `<` and no `<=>`. In 0.6.1 only `==` compiled.

## 0.6.1 - 2026-12-29

### Changes that can break your code

- With `NotNull` in the list of rules, `->` on a smart pointer reaches the
  object that it points to. Before, it reached the pointer itself. Write
  `p.get().use_count()` for `p->use_count()`.
- A `Validated<std::string, ...>` converts to `std::string_view` too. If a
  function has an overload for `const std::string&` and one for
  `std::string_view`, the call is now ambiguous. Pass `name.get()`.
- The header has `std::hash` and `std::formatter` for `Validated` types. If you
  made a partial specialization of your own for all of them, remove it.
- The text of some messages changed. `Each` says which element failed:
  `element 2: value 300: expected >= 0 and <= 100` was
  `value: expected each element >= 0 and <= 100`. Text values are escaped, and
  cut after 100 bytes.

### Added

- A `Validated` string, or another class, compares with `==` and `<`: with a
  `Validated` of the same `T`, and with anything that `T` compares with. It
  works in `std::sort` and as a key in `std::map`.
- A `Validated<std::string, ...>` passes to a function that takes a
  `std::string_view`.
- With `NotNull` in the list of rules, `->` and `*` reach the object that the
  pointer points to, for a raw pointer and for a smart one.
- `std::move(v).take()` moves the value out, for example to take a
  `std::unique_ptr` back.
- `parse(text)` makes a value from a number as text: `Quantity::parse("250")`.
- `violations(v)` returns the message of every rule that fails.
- `InText<"debug", "info">` and `NotInText`, for a fixed list of strings.
- `std::hash` and `std::formatter` for a `Validated` type, if its `T` has them.
- `Secret`, a rule that keeps the value out of the messages, for passwords and
  keys. `<<` and `std::format` do not compile for a type that has it.

### Fixed

- The header, the CMake package and the README give the version of the release.
  A test compares them.
- A number from a field of a packed struct is read by value. Before,
  `violation` read it through a reference, and in 0.6.0 each function did for a
  number of another type. That is undefined behavior for a misaligned field.
- Without exceptions, the header compiles on Clang 20 and older. Those
  versions rejected the `throw` even when nothing used the constructor.
- `MultipleOf<-1>`, or `MultipleOfVar` with a variable of -1, does not stop the
  program when the value is the smallest integer of its type.
- A message is safe to log. Control characters, quotes and backslashes in a
  text value are escaped, and text over 100 bytes is cut. Before, a newline
  or a terminal escape code in the input went into the message as it was.
- `AtMostVar` and the other `Var` rules over a `std::chrono` duration work with
  the constructor, `violation` and `check`. Before, only `try_from` compiled.
- The tests and the example do not use flags and attributes that only GCC and
  Clang have.
- The header has the text of the license, so a copy of that one file is enough.

## 0.6.0 - 2026-12-29

The header and the CMake package of this release say 0.5.1, so
`find_package(vetted 0.6)` does not find it and `find_package(vetted 0.5)`
does. Use 0.6.1.

### Changes that can break your code

- When `T` is an integer, a number of another type must be representable in
  `T`. `Quantity::try_from(65537)` was a `Quantity` of 1, and is now
  `std::nullopt`. The constructor, `check` and `violation` do the same.
  A fraction fails too: `Percent::try_from(3.99)` was a `Percent` of 3.
  `Quantity{raw}` with an `int` variable was an error on Clang and a warning
  on GCC. Now it compiles on both, and the check runs when the program does.
  `Quantity{70000}` did not compile before. Now it throws, or fails the build
  if it is `constexpr`.
- A value and a rule parameter of different integer types compare by value.
  `Validated<int, AtLeast<sizeof(Header)>>` accepted -1, and now rejects it.
  This applies to `AtLeast`, `AtMost`, `GreaterThan`, `LessThan`, `Between`,
  `In`, `NotIn` and `MultipleOf`, and to the `Var` rules, the size ones
  included.
- `OnlyBits` and `OnlyBitsVar` check the bits above a mask that is narrower
  than the value. `Validated<uint64_t, OnlyBits<0xFFu>>` accepted `1 << 40`.
- A `T` that is not a number or a pointer converts to `const T&`, not to a
  copy. `const std::string& s = make_name();` was a copy that lived as long as
  `s`, and now dangles. Clang warns about it, and so do GCC 13 and later with
  `-Wextra`. Write `std::string s = make_name();`. A `std::string&&` parameter
  does not take a validated string now. Pass `std::string(name)`.

### Fixed

- A validated string that is passed to a `const std::string&` parameter is not
  copied. Before, a view that the function returned referred to a temporary
  copy, which was a use after free.
- A value that is moved in is not copied. The constructor made one copy, and
  `try_from` made two. A conversion from another `Validated` type made one.
  A `T` that cannot be copied now works, such as
  `Validated<std::unique_ptr<int>, NotNull>`.
- `In` and `NotIn` over an `enum class`, and `InVar` and `NotInVar` over a
  container of strings, work with the constructor, `violation` and `check`.
  Before, only `try_from` compiled. The messages are `one of {0 2}` and
  `one of {"debug" "info"}`.
- The tests build with GCC 11 and 12. They are on by default in a top-level
  build, so the commands in the README stopped there with an error.

### Changed

- A message gives the number of an `enum class` value: `value 1: expected ...`.
  Before, it said only `value`.
- `FitsIn<U>` takes a floating-point value, which passes if it is a whole
  number in range.

## 0.5.1 - 2026-12-29

Only the docs, a comment in the header and the version number changed.

### Fixed

- The docs said that a value cannot become invalid after it is built. That is
  not true for a value that is moved from. The README,
  [docs/safety-and-performance.md](docs/safety-and-performance.md#a-moved-from-value-carries-no-proof)
  and the header now say so.
- The docs now say that a validated view or pointer can stop passing its rules
  if other code changes the data. See
  [docs/safety-and-performance.md](docs/safety-and-performance.md#a-view-does-not-own-what-it-proved).
- Add this changelog. The README of 0.5.0 links to it, but the file was missing.

## 0.5.0 - 2026-11-06

### Changes that can break your code

- `In` and `NotIn` need values of one type, because `values` is a
  `std::array`. `In<1, 2u>` compiled before and does not now. Write
  `In<1u, 2u>`.
- Floating-point numbers in messages use `std::format` when the library has
  it. `1e9` prints as `1e+09`, not `1000000000.000000`. Integers print the
  same as before.

### Added

- `check(v)` returns a `std::expected` with the value or the message (C++23).
- `violation(v)` returns the message of the first rule that fails, without an
  exception (C++20).
- Rule parameters that code can read, such as `AtMost<1000>::max`, and
  `value_type` and `rules` on a `Validated` type. See
  [docs/rules.md](docs/rules.md#reading-the-rules-of-a-type).
- [docs/schema.md](docs/schema.md): an example that makes a JSON Schema from
  the rules of a type.
- `VETTED_VERSION_MAJOR`, `VETTED_VERSION_MINOR` and `VETTED_VERSION_PATCH`.
- `find_package(vetted 0.5)` works. Before, it failed if you gave a version.
  Only the same minor version matches.
- Tests, with strict warnings and `-Werror`. One test builds with
  `-fno-exceptions`. The option `VETTED_BUILD_TESTS` controls them.

## 0.4.0 - 2026-09-26

### Added

- `Var` rules, for a bound that changes while the program runs:
  `AtMostVar<v>`, `InVar<c>`, `SizeAtMostVar<v>` and the others. They read a
  `std::atomic` with `load()`.

### Fixed

- `FitsInBits` and `FitsInBitsVar` accept only integers that are not wider
  than `unsigned long long`. Other types now fail to compile.
- `FitsInBitsVar` gives no shift-count warning when its variable is
  `constexpr` and out of range.

## 0.3.0 - 2026-09-26

### Added

- `Both<A, B>`, `Common<A, B>` and `Either<A, B>`, which combine `Validated`
  types with the same `T`.

## 0.2.0 - 2026-09-14

### Added

- `With<...>`, which adds rules to a type. Conversion to a type with fewer
  rules is implicit and runs no rule. Conversion to a type with more rules is
  explicit and runs only the rules that the source did not prove.
- Value rules: `NonNegative`, `Even`, `Odd`, `FitsIn`, `HasBits`, `NotNull`
  and `PortNumber`.
- `Named`, which replaces the message of a rule.
- Container rules: `NonEmpty`, `SizeIs`, `SizeAtLeast`, `SizeAtMost`,
  `SizeBetween`, `Each`, `Sorted` and `Unique`.
- Text rules: `StartsWith`, `EndsWith`, `Contains`, `OnlyChars`, `Printable`,
  `Utf8`, `Hostname`, `Ipv4Address`, `Ipv6Address`, `IpAddress`,
  `EmailAddress`, `Url`, `MacAddress` and `Uuid`.
- `operator<<` for a `Validated` type whose `T` has one.
- Messages quote the value when it is text.

### Fixed

- `FitsInBits<N>` has no undefined shift when `N` is 64 or more.
- `Url` rejects bytes outside ASCII on every platform. At first, it accepted
  them where `char` is unsigned.
- `MultipleOf<0>` fails to compile with a clear message.

## 0.1.0 - 2026-09-10

- The first version: `Validated<T, Rules...>` with a throwing constructor and
  `try_from`, the first rules about values, the combinators `AllOf`, `AnyOf`
  and `Not`, and `Satisfies`.
