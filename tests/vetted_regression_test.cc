// Regression tests: each section is a bug that let a bad value in, or that
// broke a promise in the docs. Same style as vetted_test.cc.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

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
    CHECK(Any<bool>::violation(2) == "value 2: expected representable in an unsigned 1-bit integer");
    CHECK(!Quantity::violation(250));

    // At runtime, because GCC 11 cannot compare a NaN at compile time.
    CHECK(!Percent::try_from(std::numeric_limits<double>::quiet_NaN()));

    std::atomic<int> shared{65537};
    CHECK(!Quantity::try_from(shared));
    shared = 250;
    CHECK(Quantity(shared) == 250);

    // A misaligned field of a packed struct, as in a wire format.
    struct __attribute__((packed)) Wire { char tag; int32_t quantity; } wire{'q', 65537};
    CHECK(!Quantity::try_from(wire.quantity));
    wire.quantity = 250;
    CHECK(Quantity::try_from(wire.quantity) == Quantity{250});

#if defined(__cpp_lib_expected)
    CHECK(Quantity::check(raw).error() == message);
    CHECK(Quantity::check(250).value() == 250);
#endif
}

}  // namespace

int main() {
    test_not_representable();
    if (failures == 0) std::printf("regression tests passed (C++ %ld)\n", static_cast<long>(__cplusplus));
    return failures;
}
