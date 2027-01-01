// Linked without the C++ runtime library, and with no optimization, as in the debug build of
// a small device. try_from and these rules must need nothing from that library, and no
// operator new or delete. (Hostname and a few others use substr, which does.)
#include <string_view>

#include <vetted.hpp>

using namespace vetted;

using Ssid = Validated<std::string_view, SizeAtMost<32>, Printable>;
using Name = Validated<std::string_view, CharactersAtMost<8>, AnyOf<OnlyChars<"ab\u00e9">, Contains<"usb">>>;

int main() {
    if (!Ssid::try_from(std::string_view("home")) || Ssid::try_from(std::string_view("\n"))) return 1;
    if (!Name::try_from(std::string_view("usb_1")) || Name::try_from(std::string_view("usb\xC3\xC3\xC3\xC3\xC3\xC3"))) return 2;
    if (!Name::try_from(std::string_view("b\u00e9")) || Name::try_from(std::string_view("b\xC3"))) return 3;
#if defined(__cpp_char8_t)
    using Title = Validated<std::u8string_view, Printable>;
    if (!Title::try_from(std::u8string_view(u8"a")) || Title::try_from(std::u8string_view(u8"\n"))) return 4;
#endif
    return 0;
}
