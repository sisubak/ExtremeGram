#include "components/voice_timeline.h"
#include <cassert>
#include <numeric>
#include <random>

int main() {
	auto signal = std::vector<float>(48000, 0.25f);
	std::fill(signal.begin() + 12000, signal.begin() + 36000, -1.f);
	auto renderer = Custom::by_utf8xbot_49632<int>({ { 0, 250 }, { 750, 1000 } }, 6, 50, 100, 48000);
	auto output = std::vector<float>();
	for (auto start = 0; start < 48000; start += 619) {
		renderer.append(output, signal.data() + start, std::min(619, 48000 - start));
	}
	assert(output.size() == 24000);
	assert(output.front() == 0.f && output.back() == 0.f);
	assert(*std::min_element(output.begin(), output.end()) >= 0.f);
	assert(std::abs(output[12000] - .4988156f) < .00001f);
	assert(std::abs(output[1200] - output[12000] / 2) < .00001f);
	assert(std::abs(output[21599] - output[12000] / 2) < .00001f);
	auto bypass = Custom::by_utf8xbot_49632<int>({}, 0, 0, 0, 48000);
	output.clear();
	bypass.append(output, signal.data(), int(signal.size()));
	assert(signal == output);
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
