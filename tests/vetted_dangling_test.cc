// A view of a temporary string or list. Clang 20 and later must warn about each case below
// that a DANGLING_ macro adds. The rest of this file must give no warning.
#include <string>
#include <string_view>
#include <vector>
#include <version>
#if defined(__cpp_lib_span)
#include <span>
#endif

#include <vetted.hpp>

using namespace vetted;

namespace {

using Name       = Validated<std::string, NonEmpty>;
using Title      = Validated<std::string_view, NonEmpty>;
using ShortTitle = Title::With<SizeAtMost<20>>;

std::string load() { return "a long title that a std::string puts on the heap"; }
Name load_name() { return Name{"ann"}; }

// Each of these gets a view of text that lives on.
Title from_view(std::string_view text) { return Title{text}; }
std::optional<Title> from_string(const std::string& text) { return Title::try_from(text); }
ShortTitle from_name(const Name& name) { return ShortTitle{name}; }
std::size_t size_of(Title title) { return title->size(); }

#if defined(__cpp_lib_span)
using Scores = Validated<std::span<const int>, NonEmpty>;
Scores from_list(const std::vector<int>& scores) { return Scores{scores}; }
#endif

}  // namespace

int main() {
#if defined(DANGLING_CONSTRUCTOR)
    const Title title{load()};
#elif defined(DANGLING_TRY_FROM)
    const auto title = Title::try_from(load());
#elif defined(DANGLING_NAME)
    const auto title = ShortTitle::try_from(load_name());
#elif defined(DANGLING_SPAN)
    const Scores title{std::vector<int>{1, 2}};
#elif defined(DANGLING_CHECK) && defined(__cpp_lib_expected)
    const auto title = Title::check(load());
#elif defined(DANGLING_CHECK)
    const Title title{load()};   // C++20 has no check
#else
    const std::string text = load();
    const Name        name = load_name();
    const auto        title = Title::try_from(text);
    if (from_view(text) != text || from_string(text) != title || from_name(name) != name) return 1;
#if defined(__cpp_lib_span)
    const std::vector<int> scores{1, 2};
    if (from_list(scores).size() != 2) return 1;
#endif
    // The temporary lives to the end of the line, and a std::string copies the text.
    const std::string copy{Title{load()}.get()};
    if (size_of(Title{load()}) != text.size() || size_of(ShortTitle{load_name()}) != 3 || copy != text) return 1;
    if (Name{load()}->empty() || !Name::try_from(load()) || ShortTitle::violation(load_name())) return 1;
#endif
    static_cast<void>(title);
}
