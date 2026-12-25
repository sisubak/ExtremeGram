#include "custom/components/redesign_preview.h"
#include "plugins/components/type_flow.h"

#include <QtCore/QEventLoop>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <QtGui/QColor>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>
#include <algorithm>
#include <cassert>
#include <utility>

#include "plugins/components/type_flow_presets.h"

namespace {

void TestRedesign() {
	using namespace Custom::Frost;
	const auto accent = QColor(71, 146, 196);
	for (const auto dark : { false, true }) {
		const auto base = dark ? QColor(27, 38, 49) : QColor(252, 246, 239);
		const auto ink = dark ? QColor(230, 242, 251) : QColor(38, 30, 19);
		assert(by_utf8xbot_83601(320, base, accent, true).color() == base);
		for (const auto rtl : { false, true }) {
			auto divider = QImage(80, 14, QImage::Format_ARGB32_Premultiplied);
			divider.fill(base);
			auto p = QPainter(&divider);
			PaintDivider(p, QRect(5, 4, 70, 6), ink, 70, rtl, true);
			PaintDivider(p, QRect(5, 4, 70, 6), ink, 20, rtl);
			p.end();
			for (auto y = 0; y != divider.height(); ++y) {
				for (auto x = 0; x != divider.width(); ++x) {
					const auto start = rtl ? 5 : 25;
					const auto line = (y == 9 && x >= start && x < start + 50);
					assert((divider.pixelColor(x, y) != base) == line);
				}
			}
			for (const auto mode : { 0, 1, 2 }) {
				for (const auto size : { QSize(82, 160), QSize(300, 160),
						QSize(420, 160), QSize(525, 200), QSize(840, 320) }) {
					const auto bounds = QRect(QPoint(4, 3), size);
					const auto width = size.width();
					auto image = QImage(width + 8, size.height() + 6, divider.format());
					image.fill(Qt::transparent);
					auto q = QPainter(&image);
					q.setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
					q.setClipRect(1, 1, width + 6, size.height() + 4);
					const auto clip = q.clipRegion();
					const auto pen = q.pen();
					const auto font = q.font();
					PaintRedesignPreview(q, bounds, {
						base, ink, accent, mode, mode == 1 ? 28 : 0, 12, mode == 2,
					}, QStringLiteral("Title"), QStringLiteral("Incoming"), QStringLiteral("Reply"));
					assert(q.clipRegion() == clip && q.pen() == pen && q.font() == font);
					assert(q.transform().isIdentity());
					q.end();
					assert(image.pixelColor(3, 40).alpha() == 0);
					assert(image.pixelColor(width + 4, 40).alpha() == 0);
					assert(image.pixelColor(width / 2, 40).alpha() == 255);
					if (width >= 420) {
						const auto offset = size.height() / 2;
						const auto x = rtl ? (bounds.right() - offset) : (bounds.left() + offset);
						const auto y = bounds.top() + size.height() * 3 / 10;
						assert(image.pixelColor(x, y) == accent);
					}
				}
			}
		}
	}
}

void TestFlowStyleChanges() {
	using namespace Plugins::Flow;
	const auto symbols = QStringLiteral("particle_custom_symbols");
	const auto color = QStringLiteral("cursor_custom_hex");
	const auto hint = QStringLiteral("hint_custom_text");
	const auto preset = QStringLiteral("hint_preset");
	const auto enabled = QStringLiteral("hint_enabled");
	const auto custom = FlowPresets::CustomSelection(hint, QStringLiteral("Скажи привет"));
	assert(custom.size() == 2 && custom.value(preset).toInt(-1) == 0 && custom.value(enabled).toBool());
	assert(FlowPresets::CustomSelection(hint, QStringLiteral("  ")).isEmpty());
	assert(FlowPresets::CustomSelection(symbols, QStringLiteral("☀️🌙"))
		.value(QStringLiteral("particle_type")).toInt() == 8);
	assert(FlowPresets::CustomSelection(color, QStringLiteral("00E5FF"))
		.value(QStringLiteral("cursor_color")).toInt() == 10);
	assert(FlowPresets::CursorColor(QStringLiteral(" 00E5FF ")) == QStringLiteral("#00E5FF"));
	assert(FlowPresets::CursorColor(QStringLiteral("#abc")) == QStringLiteral("#abc"));
	assert(FlowPresets::CursorColor(QStringLiteral("red")) == QStringLiteral("red"));
	assert(!QColor(FlowPresets::CursorColor(QStringLiteral("hello!"))).isValid());
	const auto settings = FlowPresets::Snapshot({
		{ symbols, QStringLiteral("✦ ☀") }, { color, QStringLiteral("AABBCC") },
		{ hint, QStringLiteral("Тихо") }, { enabled, false }, { preset, 4 },
		{ QStringLiteral("type_style"), 11 }, { QStringLiteral("particle_type"), 8 },
		{ QStringLiteral("cursor_color"), 10 },
	});
	assert(settings.value(color).toString() == QStringLiteral("#AABBCC"));
	assert(settings.value(preset).toInt() == 4 && !settings.value(enabled).toBool());
	for (const auto mix : { StyleMix::All, StyleMix::Particles, StyleMix::Cursor }) {
		auto current = settings;
		for (auto i = 0; i != 24; ++i) {
			const auto changes = RandomStyles(current, mix);
			const auto check = [&](const char *key, int count, StyleMix group) {
				const auto name = QString::fromLatin1(key);
				if (group != mix && mix != StyleMix::All) {
					assert(!changes.contains(name));
					return;
				}
				const auto next = changes.value(name).toInt(-1);
				assert(next >= 0 && next < count && next != current.value(name).toInt());
			};
			check("type_style", 11, StyleMix::All);
			check("delete_style", 6, StyleMix::All);
			check("particle_type", 8, StyleMix::Particles);
			check("particle_move", 4, StyleMix::Particles);
			check("particle_color", 3, StyleMix::Particles);
			check("cursor_style", 10, StyleMix::Cursor);
			check("cursor_color", 10, StyleMix::Cursor);
			assert(changes.size() == (mix == StyleMix::All ? 7 : mix == StyleMix::Cursor ? 2 : 3));
			current = changes;
		}
	}
}

void TestFlowPresets() {
	const auto key = QStringLiteral("user_presets_v1_json");
	const auto other = QStringLiteral("unrelated");
	const auto data = QStringLiteral("data");
	const auto name = QStringLiteral("name");
	const auto icon = QStringLiteral("icon");
	const auto hint = QStringLiteral("hint_custom_text");
	const auto color = QStringLiteral("cursor_custom_hex");
	const auto count = QStringLiteral("particle_count");
	const auto style = QStringLiteral("type_style");
	auto settings = QJsonObject{
		{ other, 123 }, { key, QStringLiteral("{broken") },
		{ hint, QStringLiteral("Тест 🌙") },
		{ QStringLiteral("hint_enabled"), true },
		{ QStringLiteral("hint_preset"), 0 },
		{ color, QStringLiteral(" #69B9F7 ") }, { count, 5 }, { style, 11 },
	};
	auto presets = FlowPresets::Read(settings);
	assert(presets.size() == 5);
	for (const auto &entry : std::as_const(presets)) assert(entry.isNull());
	const auto first = FlowPresets::Entry(0, QStringLiteral("  Вечер  "), QStringLiteral("🌙"), settings);
	presets.replace(0, first);
	presets.replace(4, FlowPresets::Entry(4, {}, {}, settings));
	FlowPresets::Write(settings, presets);
	assert(settings.value(key).isString() && settings.value(other).toInt() == 123);
	assert(QJsonDocument::fromJson(settings.value(key).toString().toUtf8()).array() == presets);
	const auto loaded = FlowPresets::Read(settings);
	assert(loaded == presets && loaded.at(0).toObject().value(name) == QStringLiteral("Вечер"));
	assert(loaded.at(0).toObject().value(icon) == QStringLiteral("🌙"));
	assert(loaded.at(4).toObject().value(name) == QStringLiteral("Мой стиль #5"));
	const auto captured = loaded.at(0).toObject().value(data).toObject();
	assert(captured.size() == 21 && !captured.contains(other) && !captured.contains(key));
	assert(captured.value(color) == QStringLiteral("#69B9F7"));
	assert(captured.value(style).toInt() == 11 && captured.value(count).toInt() == 5);
	Plugins::Flow::by_utf8xbot_82402({ { QStringLiteral("active"), true } }, captured);
	assert(Plugins::Flow::by_utf8xbot_82403() == settings.value(hint).toString());
	Plugins::Flow::by_utf8xbot_82402({}, {});
	presets.replace(0, FlowPresets::Entry(0, {}, {}, {}));
	presets.replace(4, QJsonValue::Null);
	FlowPresets::Write(settings, presets);
	assert(FlowPresets::Read(settings) == presets);
	assert(presets.at(0).toObject().value(data).toObject().value(count).toInt() == 1);
	assert(presets.at(4).isNull() && settings.value(count).toInt() == 5);

	const auto oversized = QString(79, QChar(u'я')) + QStringLiteral("🚀");
	const auto bad = QJsonObject{
		{ name, oversized }, { icon, QStringLiteral("unknown") },
		{ data, QJsonObject{
			{ count, -100 }, { style, 123 }, { other, 12 }, { hint, oversized },
			{ color, QStringLiteral("bad color") }, { QStringLiteral("type_enabled"), 0 },
		} },
	};
	const auto malformed = QJsonArray{ 42, QJsonObject{ { data, true } }, bad,
		QJsonValue::Null, QJsonValue::Null, first };
	settings.insert(key, QString::fromUtf8(QJsonDocument(malformed).toJson()));
	const auto safe = FlowPresets::Read(settings);
	assert(safe.size() == 5 && safe.at(0).isNull() && safe.at(1).isNull());
	const auto fixed = safe.at(2).toObject();
	assert(fixed.value(name).toString().size() == 28 && fixed.value(icon) == QStringLiteral("★"));
	const auto options = fixed.value(data).toObject();
	assert(!options.contains(other) && options.value(hint).toString() == oversized.left(79));
	assert(options.value(count).toInt() == 1 && options.value(style).toInt() == 11);
	assert(options.value(color) == QStringLiteral("#00E5FF"));
	assert(options.value(QStringLiteral("type_enabled")).toBool());
}

} // namespace

int main(int argc, char **argv) {
	auto app = QApplication(argc, argv);
	TestRedesign();
	TestFlowStyleChanges();
	TestFlowPresets();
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
		field.setCursorWidth(2);
		for (auto i = 0; i != 10 && !field.hasFocus(); ++i) app.processEvents();
		assert(field.hasFocus());
		app.processEvents();
		auto reduced = false;
		by_utf8xbot_82401(&field, [&] { return reduced; });
		by_utf8xbot_82401(&field, [&] { return reduced; });
		assert(field.viewport()->findChildren<QWidget*>().size() == 1);
		const auto overlay = field.viewport()->findChild<QWidget*>();
		assert(overlay && overlay->isHidden());
		const auto timer = overlay->findChild<QTimer*>();
		assert(timer && !timer->isActive());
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
		for (auto style = 0; style != 6; ++style) {
			by_utf8xbot_82402(profile, {
				{ QStringLiteral("cursor_enabled"), false },
				{ QStringLiteral("type_enabled"), false },
				{ QStringLiteral("delete_style"), style },
			});
			assert(field.cursorWidth() == 2);
			key(Qt::Key_A, QStringLiteral("а"));
			assert(overlay->isHidden());
			key(Qt::Key_Backspace, {});
			assert(overlay->isVisible() && timer->isActive());
			field.grab();
		}
		for (auto type = 0; type != 9; ++type) {
			const auto trigger = type % 3;
			const auto settings = QJsonObject{
				{ QStringLiteral("type_enabled"), false },
				{ QStringLiteral("cursor_enabled"), false },
				{ QStringLiteral("delete_enabled"), false },
				{ QStringLiteral("particles_enabled"), true },
				{ QStringLiteral("particle_trigger"), trigger },
				{ QStringLiteral("particle_type"), type },
				{ QStringLiteral("particle_move"), type % 4 },
				{ QStringLiteral("particle_color"), type % 3 },
				{ QStringLiteral("particle_count"), 999 },
				{ QStringLiteral("particle_custom_symbols"), QStringLiteral("❄ 👨‍👩‍👦") },
			};
			by_utf8xbot_82402(profile, settings);
			key(Qt::Key_B, QStringLiteral("б"));
			assert(overlay->isVisible() == (trigger != 2));
			field.grab();
			by_utf8xbot_82402(profile, settings);
			key(Qt::Key_Backspace, {});
			assert(overlay->isVisible() == (trigger != 0));
			field.grab();
		}
		for (auto style = 0; style != 11; ++style) {
			by_utf8xbot_82402(profile, {
				{ QStringLiteral("type_enabled"), false },
				{ QStringLiteral("cursor_style"), style % 10 },
				{ QStringLiteral("cursor_color"), style },
				{ QStringLiteral("cursor_custom_hex"), QStringLiteral("#ee4455") },
				{ QStringLiteral("cursor_trail"), bool(style % 2) },
				{ QStringLiteral("cursor_blink"), false },
			});
			key(Qt::Key_B, QStringLiteral("б"));
			assert(overlay->isVisible() && timer->isActive());
			assert(field.cursorWidth() == 0);
			field.grab();
		}
		const auto settle = [] {
			auto loop = QEventLoop();
			QTimer::singleShot(520, &loop, &QEventLoop::quit);
			loop.exec();
		};
		settle();
		assert(!timer->isActive());
		field.selectAll();
		assert(field.cursorWidth() == 2 && overlay->isHidden());
		by_utf8xbot_82402(profile, {
			{ QStringLiteral("cursor_enabled"), false },
			{ QStringLiteral("hint_enabled"), true },
			{ QStringLiteral("hint_preset"), 3 },
			{ QStringLiteral("particles_enabled"), true },
		});
		assert(by_utf8xbot_82403() == HintPresets().at(3));
		field.clear();
		auto preedit = QInputMethodEvent(QStringLiteral("te"), {});
		app.sendEvent(&field, &preedit);
		app.processEvents();
		assert(overlay->isHidden());
		auto commit = QInputMethodEvent();
		const auto message = QStringLiteral("тест 👨‍👩‍👦");
		commit.setCommitString(message);
		app.sendEvent(&field, &commit);
		app.processEvents();
		assert(field.toPlainText() == message && overlay->isVisible());
		field.selectAll();
		key(Qt::Key_Backspace, {});
		assert(overlay->isVisible() && field.toPlainText().isEmpty());
		settle();
		assert(overlay->isHidden() && !timer->isActive());
		by_utf8xbot_82402(profile, {
			{ QStringLiteral("cursor_enabled"), false },
			{ QStringLiteral("type_enabled"), false },
			{ QStringLiteral("particles_enabled"), true },
			{ QStringLiteral("particle_custom_symbols"), QStringLiteral("👨‍👩‍👦✦★") },
		});
		key(Qt::Key_A, QString(80, QChar(u'а')));
		assert(overlay->isHidden());
		key(Qt::Key_A, QStringLiteral("а"));
		assert(overlay->isVisible());
		field.grab();
		by_utf8xbot_82402(profile, {
			{ QStringLiteral("hint_enabled"), false },
			{ QStringLiteral("hint_custom_text"), QStringLiteral("Скрыто") },
		});
		assert(by_utf8xbot_82403().isEmpty());
		key(Qt::Key_A, QStringLiteral("а"));
		assert(field.cursorWidth() == 0);
		field.resize(field.width() + 75, field.height());
		app.processEvents();
		assert(field.cursorWidth() == 2 && overlay->isHidden());
		key(Qt::Key_A, QStringLiteral("а"));
		assert(field.cursorWidth() == 0);
		by_utf8xbot_82402({}, {});
		assert(field.cursorWidth() == 2 && !timer->isActive());
		assert(overlay->isHidden() && by_utf8xbot_82403().isEmpty());
		by_utf8xbot_82402(profile, {});
		reduced = true;
		key(Qt::Key_B, QStringLiteral("б"));
		assert(overlay->isHidden());
	}
	by_utf8xbot_82402({}, {});
}
