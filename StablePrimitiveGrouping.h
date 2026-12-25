#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

// Stable ascending grouping for a small, dense primitive-kind domain. The
// caller owns scratch storage so normal frames reuse both vector allocations.
// Unknown future kinds retain the previous comparison-sort behavior.
template <size_t KindCount, typename Item, typename KeyOf>
void StableGroupPrimitiveInstances(
    std::vector<Item>& items, std::vector<Item>& scratch, KeyOf keyOf)
{
    static_assert(KindCount > 0, "A primitive kind domain is required");
    const auto comparisonSort = [&]() {
        std::stable_sort(items.begin(), items.end(),
            [&](const Item& a, const Item& b) { return keyOf(a) < keyOf(b); });
    };
    if (&items == &scratch) {
        comparisonSort();
        return;
    }

    std::array<size_t, KindCount> counts{};
    size_t previousKey = 0;
    bool ordered = true;
    for (const Item& item : items) {
        const size_t key = static_cast<size_t>(keyOf(item));
        if (key >= KindCount) {
            comparisonSort();
            return;
        }
        ordered = ordered && key >= previousKey;
        previousKey = key;
        ++counts[key];
    }
    // Includes empty, single-kind and already grouped frames; no payload copy.
    if (ordered) {
        return;
    }

    std::array<size_t, KindCount> next{};
    for (size_t key = 1; key < KindCount; ++key) {
        next[key] = next[key - 1] + counts[key - 1];
    }
    scratch.resize(items.size());
    for (const Item& item : items) {
        scratch[next[static_cast<size_t>(keyOf(item))]++] = item;
    }
    items.swap(scratch);
}
