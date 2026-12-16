#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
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

template <typename Time>
class by_utf8xbot_49632 {
public:
	by_utf8xbot_49632(
			const std::vector<std::pair<Time, Time>> &ranges,
			int gain,
			int fadeIn,
			int fadeOut,
			int rate)
	: _gain(std::pow(10., std::clamp(gain, -24, 12) / 20.))
	, _fadeIn(std::max(0, fadeIn) * (rate / 1000.))
	, _fadeOut(std::max(0, fadeOut) * (rate / 1000.)) {
		for (const auto &[start, end] : ranges) {
			const auto left = std::int64_t(start) * rate / 1000;
			const auto right = std::int64_t(end) * rate / 1000;
			_ranges.emplace_back(left, right);
			_total += right - left;
		}
	}

	void append(std::vector<float> &queue, const float *samples, int count) {
		if (_ranges.empty()) {
			queue.insert(queue.end(), samples, samples + count);
			return;
		}
		for (auto i = 0; i < count; ++i, ++_source) {
			while (_index < _ranges.size() && _source >= _ranges[_index].second) ++_index;
			if (_index == _ranges.size()) break;
			if (_source < _ranges[_index].first) continue;
			auto multiplier = _gain;
			if (_fadeIn) multiplier *= std::min(1., _output / _fadeIn);
			if (_fadeOut) multiplier *= std::min(1., (_total - _output - 1) / _fadeOut);
			queue.push_back(float(std::clamp(samples[i] * multiplier, -1., 1.)));
			++_output;
		}
	}

private:
	std::vector<std::pair<std::int64_t, std::int64_t>> _ranges;
	std::size_t _index = 0;
	std::int64_t _source = 0;
	std::int64_t _output = 0;
	std::int64_t _total = 0;
	double _gain = 1.;
	double _fadeIn = 0.;
	double _fadeOut = 0.;
};

}
