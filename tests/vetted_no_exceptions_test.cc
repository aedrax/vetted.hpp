// Built with -fno-exceptions. The non-throwing functions must compile and
// work without exceptions: try_from, parse, parse_violation, violation,
// violations, for_each_violation and (C++23) check.
#include <cstdint>
#include <cstdio>

#include <vetted.hpp>

using Quantity = vetted::Validated<int16_t, vetted::Positive, vetted::AtMost<1000>>;

int main() {
    int failures = 0;
    if (!Quantity::try_from(250)) ++failures;
    constexpr Quantity limit = *Quantity::try_from(500);   // a constant without the constructor
    if (limit != 500) ++failures;
    if (!Quantity::parse("250") || Quantity::parse("5000")) ++failures;
    if (Quantity::parse_violation("abc") != "value \"abc\": expected a whole number") ++failures;
    if (Quantity::violations(5000).size() != 1) ++failures;
    Quantity::for_each_violation(5000, [&](auto rule) { failures += rule.requirement() == "<= 1000" ? 0 : 1; });
    if (Quantity::violation(5000) != "value 5000: expected <= 1000") ++failures;
#if defined(__cpp_lib_expected)
    if (!Quantity::check(250)) ++failures;
#endif
    std::printf(failures == 0 ? "no-exceptions test passed\n" : "no-exceptions test FAILED\n");
    return failures;
}
