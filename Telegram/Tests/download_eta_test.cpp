#include "history/view/media/history_view_download_eta.h"

#include <cassert>

int main() {
	using HistoryView::DownloadEta;
	auto eta = DownloadEta();
	assert(eta.sample(0, 0, 1000).bytesPerSecond == 0);
	assert(eta.sample(100, 25, 1000).bytesPerSecond == 0);
	const auto first = eta.sample(250, 100, 1000);
	assert(first.percent == 10);
	assert(first.bytesPerSecond == 400);
	assert(first.secondsLeft == 3);
	// Repainting the same bytes must not change the estimate.
	assert(eta.sample(900, 100, 1000).bytesPerSecond == 400);
	const auto second = eta.sample(1250, 300, 1000);
	assert(second.bytesPerSecond == 340);
	assert(second.secondsLeft == 3);
	assert(eta.sample(1400, 305, 1000).percent == 30);
	assert(eta.sample(1500, 302, 1000).bytesPerSecond == 0);
	assert(eta.sample(1750, 452, 1000).bytesPerSecond == 600);
	assert(eta.sample(17000, 452, 1000).secondsLeft == 0);
	assert(eta.sample(17250, 600, 1000).bytesPerSecond == 592);
	assert(eta.sample(17500, 700, 2000).bytesPerSecond == 0);
	assert(eta.sample(18000, 2000, 2000).percent == 100);
	assert(eta.sample(19000, 0, 0).secondsLeft == 0);
	assert(eta.sample(19500, -1, 1000).bytesPerSecond == 0);
	assert(eta.sample(20000, 3000000000LL, 4000000000LL).percent == 75);
	assert(eta.sample(21000, 3999999999LL, 4000000000LL).secondsLeft == 1);
	assert(eta.sample(20500, 3999999999LL, 4000000000LL).bytesPerSecond == 0);

	const auto fits = [](int width) {
		return [=](const QString &text) { return text.size() <= width; };
	};
	const auto speed = QStringLiteral("10 MB/s");
	const auto time = QStringLiteral("~00:42");
	assert(DownloadEta::label(40, speed, time, fits(30))
		== QStringLiteral("40% • 10 MB/s • ~00:42"));
	assert(DownloadEta::label(40, speed, time, fits(12))
		== QStringLiteral("40% • ~00:42"));
	assert(DownloadEta::label(40, speed, time, fits(8)) == QStringLiteral("40%"));
	assert(DownloadEta::label(40, speed, time, fits(2)).isEmpty());
	assert(DownloadEta::label(40, speed, {}, fits(30))
		== QStringLiteral("40% • 10 MB/s"));
	assert(DownloadEta::label(40, {}, time, fits(30))
		== QStringLiteral("40% • ~00:42"));
	assert(DownloadEta::label(40, {}, {}, fits(30)) == QStringLiteral("40%"));
}
