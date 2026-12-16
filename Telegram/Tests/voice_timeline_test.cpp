#include "components/voice_timeline.h"
#include <cassert>
#include <numeric>
#include <random>

int main() {
	auto random = std::mt19937(404);
	for (auto test = 0; test < 2000; ++test) {
		auto ranges = std::vector<std::pair<int, int>>{ { 0, 1000 } };
		auto expected = std::vector<int>(1000);
		std::iota(expected.begin(), expected.end(), 0);
		for (auto step = 0; step < 30 && !expected.empty(); ++step) {
			auto left = int(random() % (expected.size() + 1));
			auto right = int(random() % (expected.size() + 1));
			if (left > right) std::swap(left, right);
			const auto remove = (random() % 3 != 0);
			ranges = Custom::by_utf8xbot_81367(ranges, left, right, remove);
			if (remove) {
				expected.erase(expected.begin() + left, expected.begin() + right);
			} else {
				expected = std::vector<int>(expected.begin() + left, expected.begin() + right);
			}
			auto actual = std::vector<int>();
			for (const auto &[start, end] : ranges) {
				assert(start < end);
				for (auto i = start; i < end; ++i) actual.push_back(i);
			}
			assert(actual == expected);
		}
	}
}
