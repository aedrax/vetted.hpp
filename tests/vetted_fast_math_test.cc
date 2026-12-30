// Built with fast math, in three ways: without the rule Finite, which must
// compile; with it, which must not; and with it and -fno-finite-math-only, which
// must reject NaN and infinity. See CMakeLists.txt.
#include <vector>

#include <vetted.hpp>

using namespace vetted;

int main(int argc, char**) {
#if defined(USE_FINITE_IN_A_LIST)
    using Gains = Validated<std::vector<Validated<double>>, Each<Finite>>;
    if (Gains::try_from({Validated<double>{0.0 / (argc - 1)}})) return 4;
#endif
#if defined(USE_FINITE)
    using Gain = Validated<double, Finite, Between<0.0, 1.0>>;
    const double zero = argc - 1;   // the compiler does not know the value
    if (Gain::try_from(zero / zero) || Validated<double, Finite>::try_from(1 / zero)) return 1;
    if (!Gain::try_from(zero)) return 2;
#endif
    // An integer is always finite, so this compiles with fast math too.
    return Validated<int, Finite>::try_from(argc) && Validated<double, AtLeast<0.0>>::try_from(0.5) ? 0 : 3;
}
