#include "plugins/components/dancing_frog.h"

#include <QtCore/QEventLoop>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QPixmap>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStyle>
#include <cassert>

namespace {

void Wait(int ms) {
	QEventLoop loop;
	QTimer::singleShot(ms, &loop, &QEventLoop::quit);
	loop.exec();
}

} // namespace

int main(int argc, char *argv[]) {
	using namespace Plugins::DancingFrog;
	QApplication app(argc, argv);
	QWidget window;
	window.resize(710, 510);
	window.show();
	QJsonObject saved;
	auto allow = false;
	auto saves = 0;
	const auto save = [&](QJsonObject data) {
		++saves;
		if (!allow) return false;
		saved = data;
		return true;
	};
	const auto first = QStringLiteral("dancing_frog");
	const auto second = QStringLiteral("dancing_frog_2");
	Attach(&window, {}, save, 100, 3);
	const auto frog = QPointer<QWidget>(window.findChild<QWidget*>(first));
	assert(frog && frog->isVisible() && frog->width() == 120);
	assert(frog->testAttribute(Qt::WA_TransparentForMouseEvents));
	assert(!frog->grab().isNull());
	const auto start = frog->pos();
	Wait(155);
	if (window.style()->styleHint(QStyle::SH_Widget_Animate, nullptr, &window)) {
		assert(frog->pos() != start);
	}
	ShowSettings(&window);
	ShowSettings(&window);
	assert(window.findChildren<QDialog*>().size() == 1);
	const auto dialog = window.findChild<QDialog*>();
	dialog->findChild<QSpinBox*>(QStringLiteral("frog_count"))->setValue(2);
	dialog->findChild<QSpinBox*>(QStringLiteral("size_dp_2"))->setValue(85);
	dialog->findChild<QComboBox*>(QStringLiteral("move_mode_2"))->setCurrentIndex(3);
	const auto button = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save);
	button->click();
	assert(saves == 1 && dialog->isVisible() && !window.findChild<QWidget*>(second));
	allow = true;
	button->click();
	assert(saves == 2 && !dialog->isVisible());
	assert(window.findChild<QWidget*>(second)->width() == 85);
	assert(saved.value(QStringLiteral("move_mode_2")).toInt() == 3);
	Attach(&window, saved, save, 200, 3);
	assert(frog && frog->width() == 240);
	window.resize(50, 30);
	Wait(50);
	assert(window.rect().contains(frog->geometry()));
	window.resize(710, 510);
	for (auto mode = 0; mode != 4; ++mode) {
		saved.insert(QStringLiteral("move_mode"), mode);
		Attach(&window, saved, save, 100, 3);
		Wait(80);
		assert(window.rect().contains(frog->geometry()));
	}
	saved.insert(QStringLiteral("reduced_motion"), true);
	Attach(&window, saved, save, 100, 3);
	const auto stopped = frog->pos();
	Wait(150);
	assert(frog->pos() == stopped);
	{
		QWidget other;
		other.show();
		saved.insert(QStringLiteral("frog_count"), 1000);
		Attach(&other, saved, save, 100, 3);
		assert(!frog && !window.findChild<QWidget*>(second));
		assert(other.findChildren<QWidget*>().size() == 5);
		saved.insert(QStringLiteral("frog_count"), 0);
		Attach(&other, saved, save, 100, 3);
		assert(other.findChildren<QWidget*>().isEmpty());
		ShowSettings(&other);
	}
	Attach(&window, {}, save, 100, 4);
	ShowSettings(&window);
	Close();
	Close();
	assert(!window.findChild<QWidget*>(first));
	assert(saves == 2);
}
