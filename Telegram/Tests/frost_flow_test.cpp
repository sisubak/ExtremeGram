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
