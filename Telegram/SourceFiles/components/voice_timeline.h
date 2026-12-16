#pragma once

#include <algorithm>
#include <utility>
#include <vector>

namespace Custom {

template <typename Time>
std::vector<std::pair<Time, Time>> by_utf8xbot_81367(
		const std::vector<std::pair<Time, Time>> &source,
		Time from,
		Time till,
		bool remove) {
	auto result = std::vector<std::pair<Time, Time>>();
	auto position = Time();
	for (const auto &[start, end] : source) {
		const auto length = end - start;
		const auto left = std::clamp(from - position, Time(), length);
		const auto right = std::clamp(till - position, left, length);
		if (remove) {
			if (left) result.emplace_back(start, start + left);
			if (right < length) result.emplace_back(start + right, end);
		} else if (right > left) {
			result.emplace_back(start + left, start + right);
		}
		position += length;
	}
	return result;
}

}
