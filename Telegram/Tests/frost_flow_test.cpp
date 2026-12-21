#include "custom/components/frost.h"
#include "plugins/components/type_flow.h"

#include <QtCore/QJsonArray>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>
#include <cassert>

int main(int argc, char **argv) {
	auto app = QApplication(argc, argv);
	using namespace Custom::Frost;
	for (auto size : { QSize(1, 1), QSize(1, 30), QSize(18, 7), QSize(288, 180) }) {
		auto uniform = QImage(size, QImage::Format_ARGB32_Premultiplied);
		uniform.fill(QColor(64, 105, 78, 140));
		const auto before = uniform.copy();
		by_utf8xbot_81201(uniform, 9);
		assert(uniform == before);
	}
	auto impulse = QImage(51, 51, QImage::Format_ARGB32_Premultiplied);
	impulse.fill(Qt::black);
	impulse.setPixel(25, 25, qRgb(255, 255, 255));
	by_utf8xbot_81201(impulse, 2);
	const auto red = [&](int x, int y) { return qRed(impulse.pixel(x, y)); };
	assert(red(25, 25) > 0 && red(25, 25) < 255);
	assert(red(24, 25) == red(26, 25));
	assert(std::abs(red(25, 26) - red(26, 25)) <= 1);
	assert(red(0, 0) == 0);
	assert(by_utf8xbot_81202(10., 0.) == 0.);
	assert(by_utf8xbot_81202(10., 1.) == 10.);
	assert(by_utf8xbot_81202(10., .4) > 10.);
	for (auto i = 0; i <= 100; ++i) {
		const auto progress = by_utf8xbot_81202(1., i / 100.);
		assert(progress >= 0. && progress < 1.05);
	}

	for (const auto scale : { 1, 2 }) {
		for (const auto ultra : { false, true }) {
			for (const auto &base : { QColor(27, 38, 49), QColor(245, 245, 245) }) {
				const auto accent = QColor(72, 162, 230);
				const auto brush = by_utf8xbot_83601(320, base, accent, ultra);
				auto direct = QImage(320 * scale, 240 * scale, QImage::Format_ARGB32_Premultiplied);
				direct.setDevicePixelRatio(scale);
				direct.fill(Qt::transparent);
				{
					auto painter = QPainter(&direct);
					painter.translate(0, -37);
					painter.fillRect(QRect(0, 0, 320, 320), brush);
				}
				auto row = QImage(320 * scale, 60 * scale, direct.format());
				row.setDevicePixelRatio(scale);
				row.fill(Qt::transparent);
				{
					auto painter = QPainter(&row);
					painter.fillRect(QRect(0, 0, 320, 60), brush);
				}
				assert(row == direct.copy(0, 23 * scale, row.width(), row.height()));
				assert(row == direct.copy(0, 83 * scale, row.width(), row.height()));
				auto partial = row.copy();
				{
					auto painter = QPainter(&partial);
					painter.setClipRect(27, 12, 72, 27);
					painter.fillRect(QRect(0, 0, 320, 60), brush);
				}
				for (auto y = 0; y != row.height(); ++y) {
					for (auto x = 0; x != row.width(); ++x) {
						const auto a = row.pixel(x, y);
						const auto b = partial.pixel(x, y);
						assert(std::abs(qRed(a) - qRed(b)) <= 1);
						assert(std::abs(qGreen(a) - qGreen(b)) <= 1);
						assert(std::abs(qBlue(a) - qBlue(b)) <= 1);
						assert(qAlpha(a) == qAlpha(b));
					}
				}
				for (const auto outgoing : { true, false }) {
					auto bubble = row.copy();
					auto painter = QPainter(&bubble);
					painter.setClipRect(0, 0, 175, 60);
					const auto pen = painter.pen();
					const auto bounds = QRect(12, 5, 226, 50);
					const auto normal = by_utf8xbot_83602(painter, bounds, base, accent, 18, outgoing, ultra);
					const auto corner = QPointF(outgoing ? 235 : 15, 8);
					assert(!normal.contains(corner));
					assert(normal.contains(bounds.center()));
					assert(painter.pen() == pen);
					painter.end();
					assert(row.pixel(80 * scale, 25 * scale) != bubble.pixel(80 * scale, 25 * scale));
					assert(row.pixel(182 * scale, 25 * scale) == bubble.pixel(182 * scale, 25 * scale));
					auto selected = row.copy();
					auto highlight = QPainter(&selected);
					by_utf8xbot_83602(highlight, QRect(12, 5, 226, 50), base, accent, 18, outgoing, ultra, true);
					highlight.end();
					auto series = row.copy();
					auto group = QPainter(&series);
					const auto connected = by_utf8xbot_83602(group, bounds, base, accent, 18,
						outgoing, ultra, false, { !outgoing, outgoing, outgoing, !outgoing });
					assert(connected.contains(corner));
					assert(!connected.contains(QPointF(outgoing ? 15 : 235, 8)));
					assert(connected.boundingRect() == normal.boundingRect());
					assert(by_utf8xbot_83602(group, QRect(), base, accent, 18, outgoing, ultra).isEmpty());
					group.end();
					assert(selected.pixel(80 * scale, 25 * scale) == base.rgb());
					assert(selected.pixel(0, 0) == row.pixel(0, 0));
				}
			}
		}
	}

	using namespace Plugins::Flow;
	{
		auto field = QTextEdit();
		field.show();
		field.setFocus();
		for (auto i = 0; i != 10 && !field.hasFocus(); ++i) app.processEvents();
		assert(field.hasFocus());
		app.processEvents();
		auto reduced = false;
		by_utf8xbot_82401(&field, [&] { return reduced; });
		const auto overlay = field.viewport()->findChild<QWidget*>();
		assert(overlay && overlay->isHidden());
		const auto key = [&](int code, QString text) {
			auto event = QKeyEvent(QEvent::KeyPress, code, Qt::NoModifier, text);
			app.sendEvent(&field, &event);
			app.processEvents();
		};
		const auto profile = QJsonObject{
			{ QStringLiteral("durations"), QJsonArray{ 45, 65, 85, 110, 150, 200, 270 } }
		};
		for (auto style = 0; style != 12; ++style) {
			by_utf8xbot_82402(profile, {
				{ QStringLiteral("particles_enabled"), true },
				{ QStringLiteral("type_style"), style },
				{ QStringLiteral("hint_custom_text"), QStringLiteral("Привет") }
			});
			assert(by_utf8xbot_82403() == QStringLiteral("Привет"));
			key(Qt::Key_A, QStringLiteral("а"));
			assert(overlay->isVisible());
			field.grab();
		}
		assert(field.toPlainText() == QString(12, QChar(u'а')));
		key(Qt::Key_Backspace, {});
		assert(field.toPlainText().size() == 11);
		by_utf8xbot_82402({}, {});
		assert(overlay->isHidden() && by_utf8xbot_82403().isEmpty());
		by_utf8xbot_82402(profile, {});
		reduced = true;
		key(Qt::Key_B, QStringLiteral("б"));
		assert(overlay->isHidden());
	}
	by_utf8xbot_82402({}, {});
}
