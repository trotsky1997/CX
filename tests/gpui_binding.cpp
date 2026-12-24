#include "support/cx/gpui/binding.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct SampleModel {
    std::string name;
    int count = 0;

    friend bool operator==(const SampleModel&, const SampleModel&) = default;
};

cx::gpui::ModelBinding<SampleModel>::DecodeResult decode(std::string_view text) {
    const auto separator = text.find('|');
    if (separator == std::string_view::npos) {
        return std::unexpected("expected name|count");
    }

    int count = 0;
    const auto count_text = text.substr(separator + 1);
    if (count_text.empty()) {
        return std::unexpected("count is empty");
    }
    for (const char character : count_text) {
        if (character < '0' || character > '9') {
            return std::unexpected("count must be a non-negative integer");
        }
        count = count * 10 + (character - '0');
    }
    return SampleModel{std::string(text.substr(0, separator)), count};
}

cx::gpui::ModelBinding<SampleModel>::EncodeResult encode(const SampleModel& model) {
    return model.name + '|' + std::to_string(model.count);
}

} // namespace

int main() {
    cx::gpui::State<SampleModel> state(SampleModel{"initial", 1});
    cx::gpui::ModelBinding<SampleModel> binding(state, decode, encode);

    auto subscription = binding.subscribe([](const SampleModel&) {});
    (void)subscription;

    auto loaded = binding.load("sample|42");
    assert(loaded);
    assert(state.get() == SampleModel{"sample", 42});

    auto saved = binding.save();
    assert(saved);
    assert(*saved == "sample|42");

    auto failed = binding.load("invalid");
    assert(!failed);
    assert(state.get() == SampleModel{"sample", 42});

    auto owned_state = std::make_shared<cx::gpui::State<SampleModel>>(SampleModel{"owned", 7});
    cx::gpui::ModelBinding<SampleModel> owned_binding(
        *owned_state, decode, encode, std::static_pointer_cast<void>(owned_state));
    owned_state.reset();
    auto owned_saved = owned_binding.save();
    assert(owned_saved);
    assert(*owned_saved == "owned|7");

    std::vector<SampleModel> events;
    cx::gpui::State<SampleModel> observed_state(SampleModel{"before", 0});
    cx::gpui::ModelBinding<SampleModel> observed_binding(observed_state, decode, encode);
    auto observer = observed_binding.subscribe([&events](const SampleModel& value) {
        events.push_back(value);
    });
    (void)observed_binding.load("after|3");
    assert(events.size() == 1);
    assert(events.front() == SampleModel{"after", 3});
}
