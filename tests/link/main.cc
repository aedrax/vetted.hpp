// The types of a shared header must be the same types in each .cc file. A lambda
// in one of them is not, and then this program does not link. The header is the
// one of the example, because people copy it.
#include "../../examples/domain.hpp"

int seats(PlayerCount players);     // in other.cc
int retries(RetryCount count);

int main() { return seats(PlayerCount{2}) == 2 && retries(RetryCount{3}) == 3 ? 0 : 1; }
