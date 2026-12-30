// Built in three ways: as it is, which must compile, and with each of the two
// types that no value passes, which must not. See CMakeLists.txt.
#include <string>

#include <vetted.hpp>

using namespace vetted;

int main() {
#if defined(REVERSED_BETWEEN)
    return Validated<int, Between<100, 0>>::try_from(50).has_value();
#elif defined(REVERSED_SIZE_BETWEEN)
    return Validated<std::string, SizeBetween<10, 5>>::try_from("seven").has_value();
#else
    return Validated<int, Between<0, 0>>::try_from(0) && Validated<std::string, SizeBetween<5, 5>>::try_from("seven") ? 0 : 1;
#endif
}
