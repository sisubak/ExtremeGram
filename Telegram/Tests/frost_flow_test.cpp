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
	for (const auto scale : { 1, 2, 3 }) {
		for (const auto bubble : { true, false }) {
			auto image = QImage(284 * scale, 80 * scale, QImage::Format_ARGB32_Premultiplied);
			image.setDevicePixelRatio(scale);
			image.fill(Qt::transparent);
			auto gradient = QLinearGradient(0, 0, 240, 0);
			gradient.setColorAt(0., Qt::red);
			gradient.setColorAt(.5, Qt::blue);
			gradient.setColorAt(1., Qt::red);
			auto painter = QPainter(&image);
			painter.setClipRect(0, 0, 265, 80);
			const auto clip = painter.clipRegion();
			by_utf8xbot_86242(painter, QRect(30, 10, 240, 60), 10, 4, QBrush(gradient), bubble);
			assert(painter.transform().isIdentity() && painter.opacity() == 1.);
			assert(clip == painter.clipRegion());
			painter.end();
			assert(image.pixelColor(31 * scale, 40 * scale).blue() > 230);
			assert(image.pixelColor(31 * scale, 20 * scale).red() > 150);
			assert(image.pixelColor(30 * scale, 10 * scale).alpha() == 0);
			assert(image.pixelColor(266 * scale, 40 * scale).alpha() == 0);
			const auto alpha = image.pixelColor(120 * scale, 40 * scale).alpha();
			assert(bubble ? (alpha >= 39 && alpha <= 42) : !alpha);
		}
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
		auto layer = QImage(60 * scale, 32 * scale, QImage::Format_ARGB32_Premultiplied);
		layer.setDevicePixelRatio(scale);
		layer.fill(Qt::black);
		const auto panel = QRect(0, 0, 60, 32);
		const auto tint = QColor(27, 30, 44, 159);
		{
			auto painter = QPainter(&layer);
			by_utf8xbot_83615(painter, panel, tint);
			painter.fillRect(0, 0, 8, 8, Qt::white);
		}
		const auto before = layer.copy();
		{
			auto painter = QPainter(&layer);
			painter.setClipRect(11, 3, 25, 16);
			painter.setOpacity(.4);
			for (auto i = 0; i != 20; ++i) {
				by_utf8xbot_83615(painter, panel, tint);
			}
			assert(painter.compositionMode() == QPainter::CompositionMode_SourceOver);
			assert(painter.opacity() == .4);
		}
		assert(layer == before);
		assert(qAlpha(layer.pixel(18 * scale, 9 * scale)) == tint.alpha());
		const auto composite = [&](QColor background) {
			auto result = layer.copy();
			auto painter = QPainter(&result);
			painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
			painter.fillRect(panel, background);
			painter.end();
			assert(result.pixelColor(3 * scale, 3 * scale) == QColor(Qt::white));
			return result.pixelColor(18 * scale, 9 * scale);
		};
		const auto warm = composite(Qt::red);
		const auto cool = composite(Qt::blue);
		assert(warm.red() > cool.red());
		assert(warm.blue() < cool.blue());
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
