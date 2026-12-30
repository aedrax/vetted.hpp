# Reading and writing JSON

JSON from outside is untrusted input, so read each field into a `Validated`
type. This page uses [nlohmann/json](https://github.com/nlohmann/json). The
library itself does not depend on it. Copy the code that you need.

## An adapter for every type

nlohmann/json reads a type through `adl_serializer`. One specialization covers
every `Validated` type:

```cpp
#include <ranges>

#include <nlohmann/json.hpp>
#include <vetted.hpp>

// Throws if T cannot hold a number in j. get<int16_t>() does not check: it cuts
// 70000 down to 4464, and reads `true` as 1, also in a list or a map.
template <typename T>
void check_numbers(const nlohmann::json& j) {
    if constexpr (std::is_enum_v<T>) {
        if (j.is_number()) check_numbers<std::underlying_type_t<T>>(j);   // it can be text too
    } else if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
        using Number = vetted::Validated<T>;   // no rules, so it checks only the range
        if (j.is_number_unsigned())   Number{j.get<std::uint64_t>()};
        else if (j.is_number_float()) Number{j.get<double>()};
        else                          Number{j.get<std::int64_t>()};   // throws if j is not a number
    } else if constexpr (std::is_floating_point_v<T>) {
        static_cast<void>(j.get<double>());   // throws if j is not a number. get<float>() reads `true` as 1
    } else if constexpr (requires { typename T::mapped_type; }) {
        if (j.is_object()) for (const auto& value : j) check_numbers<typename T::mapped_type>(value);
    } else if constexpr (std::ranges::range<T>) {
        if (j.is_array()) for (const auto& value : j) check_numbers<std::ranges::range_value_t<T>>(value);
    }
}

template <typename T, vetted::RuleFor<T>... Rules>
struct nlohmann::adl_serializer<vetted::Validated<T, Rules...>> {
    using Value = vetted::Validated<T, Rules...>;

    static Value from_json(const json& j) {
        check_numbers<T>(j);
        return Value{j.get<T>()};
    }
    static void from_json(const json& j, Value& value) { value = from_json(j); }   // for get_to and the macros

    static void to_json(json& j, const Value& value) { j = value.get(); }
};
```

`from_json` throws `std::invalid_argument` if a rule fails. nlohmann/json throws
its own exception if the field has the wrong type or is missing. Both come from
`std::exception`.

Always write `.get<Quantity>()`. Do not give the JSON value to the type:
`Quantity::try_from(body["quantity"])` accepts 65537 as a 1, because nlohmann/json
converts the value to an `int16_t` before the library sees it.

`check_numbers` is important. Without it, 70000 becomes 4464 before a rule can see
it. It looks at a number, an `enum class`, a list, and a map with text as the key,
at any depth. It does not look into a struct of your own, a `std::pair`, a
`std::tuple`, or a map with another key. Give those `Validated` members. A
`float` rounds, and a number that is too large becomes infinity, so give it the
rule `Finite`.

## One field, a list, and writing

```cpp
using Quantity = vetted::Validated<int16_t, vetted::Positive, vetted::AtMost<1000>>;
using Name     = vetted::Validated<std::string, vetted::NonEmpty, vetted::SizeAtMost<40>>;

const auto body     = nlohmann::json::parse(R"({"quantity": 250, "name": "tea", "tags": ["hot", "new"]})");
const auto quantity = body.at("quantity").get<Quantity>();
const auto tags     = body.at("tags").get<std::vector<Name>>();

const nlohmann::json reply = {{"quantity", quantity}, {"tags", tags}};   // {"quantity":250,"tags":["hot","new"]}
```

`to_json` writes the value of a type with the rule `Secret` too. JSON output is a
decision to send the value, so remove such a field before you log the JSON.

## A struct

The macros of nlohmann/json work for a struct with `Validated` members:

```cpp
struct Item {
    Quantity quantity{1};
    Name     name{"unnamed"};
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Item, quantity, name)

const auto item = body.get<Item>();   // throws if a field is missing or a rule fails
```

The macro makes an empty `Item` first. A `Validated` type has no default value, so
give each member one that passes the rules. With this macro, that value never gets
out of `get`. With `NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT`, a missing
field keeps it.

The first bad field throws, and the message does not name the field. For all the
problems with their names, read each field alone, as below.

## All the problems at one time

A reply to a bad request must name every field that is wrong. Read each field
alone, and keep the message:

```cpp
struct Order {
    Quantity quantity;
    Name     name;
};

template <typename V>
std::optional<V> read(const nlohmann::json& body, const char* key, std::vector<std::string>& problems) {
    try {
        return body.at(key).get<V>();
    } catch (const std::exception& error) {
        problems.push_back(std::string(key) + ": " + error.what());
        return std::nullopt;
    }
}

std::optional<Order> read_order(const nlohmann::json& body, std::vector<std::string>& problems) {
    auto quantity = read<Quantity>(body, "quantity", problems);
    auto name     = read<Name>(body, "name", problems);
    if (!quantity || !name) return std::nullopt;
    return Order{*quantity, *std::move(name)};
}
```

`{"quantity": 70000, "name": ""}` gives two messages:

```
quantity: value 70000: expected representable in a signed 16-bit integer
name: value "": expected non-empty
```

For codes in place of messages, see
[Error codes and translated messages](rules.md#error-codes-and-translated-messages).

## Other libraries

A `Validated` type has no default constructor, because a value with no check
must not exist. Some libraries fill an object that is already there, and need
one. For those, read a plain struct and convert it, as
[structs.md](structs.md) does for a wire format. Give the plain struct wide
types, such as `int64_t` for each number, unless the library checks the range.
