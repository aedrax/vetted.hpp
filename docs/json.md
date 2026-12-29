# Reading and writing JSON

JSON from outside is untrusted input, so read each field into a `Validated`
type. This page uses [nlohmann/json](https://github.com/nlohmann/json). The
library itself does not depend on it. Copy the code that you need.

## An adapter for every type

nlohmann/json reads a type through `adl_serializer`. One specialization covers
every `Validated` type:

```cpp
#include <nlohmann/json.hpp>
#include <vetted.hpp>

template <typename T, vetted::RuleFor<T>... Rules>
struct nlohmann::adl_serializer<vetted::Validated<T, Rules...>> {
    using Value = vetted::Validated<T, Rules...>;

    static Value from_json(const json& j) {
        if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
            // The number as it is in the text. get<int16_t>() cuts 70000 down to 4464.
            if (j.is_number_unsigned()) return Value{j.get<std::uint64_t>()};
            if (j.is_number_float())    return Value{j.get<double>()};
            return Value{j.get<std::int64_t>()};
        } else {
            return Value{j.get<T>()};
        }
    }

    static void to_json(json& j, const Value& value) { j = value.get(); }
};
```

`from_json` throws `std::invalid_argument` if a rule fails. nlohmann/json throws
its own exception if the field has the wrong type or is missing. Both come from
`std::exception`.

The first part is important. `j.get<int16_t>()` does not check the range, so
70000 becomes 4464 before a rule can see it. The adapter gives the full number
to `Validated`, and that rejects it.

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
