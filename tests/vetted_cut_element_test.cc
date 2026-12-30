// Built in two ways: as it is, which must compile, and with a list of double, which must
// not. C++ would change each element to an int before the rule. See CMakeLists.txt.
#include <list>
#include <string>

#include <vetted.hpp>

using namespace vetted;

struct Small {
    static bool passes(int n) { return n < 100; }
    static std::string requirement() { return "< 100"; }
};
#if defined(CUT_ELEMENT)
using Number = double;
#else
using Number = short;
#endif

int main() {
    return Validated<std::list<Number>, Each<Small>>::try_from({Number{99}}) ? 0 : 1;
}
