// Linked without the C++ runtime library, and with no optimization, as in the debug build of
// a small device. try_from and these rules must need nothing from that library, and no
// operator new or delete. (Hostname and a few others use substr, which does.)
#include <vetted.hpp>   // and nothing else: this one includes what the README uses, such as uint16_t

using namespace vetted;

using Ssid = Validated<std::string_view, SizeAtMost<32>, Printable>;
using Port = Validated<uint16_t, PortNumber>;
using Name = Validated<std::string_view, CharactersAtMost<8>, AnyOf<OnlyChars<"ab\u00e9">, Contains<"usb">>>;

int main() {
    if (!Port::try_from(80) || Port::try_from(0)) return 5;
    if (!Ssid::try_from(std::string_view("home")) || Ssid::try_from(std::string_view("\n"))) return 1;
    if (!Name::try_from(std::string_view("usb_1")) || Name::try_from(std::string_view("usb\xC3\xC3\xC3\xC3\xC3\xC3"))) return 2;
    if (!Name::try_from(std::string_view("b\u00e9")) || Name::try_from(std::string_view("b\xC3"))) return 3;
#if defined(__cpp_char8_t)
    using Title = Validated<std::u8string_view, Printable>;
    if (!Title::try_from(std::u8string_view(u8"a")) || Title::try_from(std::u8string_view(u8"\n"))) return 4;
#endif
    return 0;
}
