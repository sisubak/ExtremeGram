/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

#include <algorithm>
#include <cmath>

namespace HistoryView {

class DownloadEta {
public:
	struct Estimate {
		int percent = 0;
		qint64 bytesPerSecond = 0;
		qint64 secondsLeft = 0;
	};

	[[nodiscard]] Estimate sample(qint64 now, qint64 loaded, qint64 total) {
		if (total <= 0 || loaded < 0 || loaded >= total) {
			*this = {};
			return { (total > 0 && loaded >= total) ? 100 : 0 };
		}
		const auto elapsed = now - _sampleTime;
		if (total != _total || loaded < _lastLoaded || elapsed < 0
				|| elapsed > 15000) {
			_total = total;
			_sampleTime = now;
			_sampleBytes = loaded;
			_speed = 0.;
		} else if (elapsed >= 250 && loaded > _sampleBytes) {
			// Paint calls between actual progress updates aren't samples.
			const auto speed = (loaded - _sampleBytes) * 1000. / elapsed;
			_speed = (_speed > 0.) ? (_speed * .7 + speed * .3) : speed;
			_sampleTime = now;
			_sampleBytes = loaded;
		}
		_lastLoaded = loaded;
		return {
			.percent = std::min(99, int(100. * loaded / total)),
			.bytesPerSecond = qint64(std::round(_speed)),
			.secondsLeft = (_speed > 1.)
				? qint64(std::ceil((total - loaded) / _speed))
				: 0,
		};
	}

	template <typename Fits>
	[[nodiscard]] static QString label(
			int percent,
			const QString &speed,
			const QString &remaining,
			Fits fits) {
		const QString progress = QString::number(percent) + QLatin1Char('%');
		const auto separator = QStringLiteral(" • ");
		const QString suffix = remaining.isEmpty()
			? QString()
			: QString(separator + remaining);
		if (!speed.isEmpty()) {
			const QString full = progress + separator + speed + suffix;
			if (fits(full)) {
				return full;
			}
		}
		if (!suffix.isEmpty() && fits(progress + suffix)) {
			return progress + suffix;
		}
		return fits(progress) ? progress : QString();
	}

private:
	qint64 _total = 0;
	qint64 _lastLoaded = 0;
	qint64 _sampleTime = 0;
	qint64 _sampleBytes = 0;
	double _speed = 0.;
};

} // namespace HistoryView
