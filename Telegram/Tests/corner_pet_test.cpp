#include "plugins/components/corner_pet.h"

#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QVariantAnimation>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <cassert>
#include <cmath>

namespace {

void Drain() {
	QCoreApplication::processEvents();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QImage Snapshot(QWidget *widget) {
	auto image = QImage(widget->size(), QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	// QWidget::render otherwise shifts the mask's bounding box to (0, 0).
	widget->render(&image, widget->mask().boundingRect().topLeft(), {}, QWidget::DrawChildren);
	return image;
}

void Mouse(QWidget *widget, QEvent::Type type, QPoint global, quint64 timestamp = 0) {
	auto event = QMouseEvent(type, widget->mapFromGlobal(global), global,
		type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
		Qt::NoModifier);
	event.setTimestamp(timestamp);
	QApplication::sendEvent(widget, &event);
}

void Drag(QWidget *pet, QPoint delta, int delay) {
	const auto start = pet->mapToGlobal(QPoint(pet->width() / 2, pet->height() * 3 / 4));
	Mouse(pet, QEvent::MouseButtonPress, start, 1000);
	Mouse(pet, QEvent::MouseMove, start + delta, 1010);
	Mouse(pet, QEvent::MouseButtonRelease, start + delta, 1010 + delay);
}

void Stroke(QWidget *pet, QPoint at) {
	const auto head = pet->mapToGlobal(at);
	Mouse(pet, QEvent::MouseButtonPress, head);
	for (const auto x : { 16, -16, 16, -16 }) {
		Mouse(pet, QEvent::MouseMove, head + QPoint(x, 0));
	}
	Mouse(pet, QEvent::MouseButtonRelease, head);
}

void Throw(QWidget *pet) {
	auto flight = pet->findChild<QVariantAnimation*>(QStringLiteral("kittenFlight"));
	Drag(pet, QPoint(-45, 0), 1);
	assert(flight->state() == QAbstractAnimation::Running);
	flight->setCurrentTime(60);
}

void FireTimer(QWidget *widget, int interval) {
	for (const auto timer : widget->findChildren<QTimer*>()) {
		assert(timer->isSingleShot());
		if (timer->isActive() && timer->interval() == interval) {
			timer->start(0);
			Drain();
			return;
		}
	}
	assert(false);
}

void TestSaveFailure(QWidget *window) {
	using namespace Plugins::CornerPet;
	const auto initial = QJsonObject{
		{ QStringLiteral("unrelated"), 42 },
		{ QStringLiteral("reduced_motion"), true },
		{ QStringLiteral("boykisser_count"), 2 },
		{ QStringLiteral("width_dp_2"), QStringLiteral("155") },
		{ QStringLiteral("pos_right_dp_2"), 78 },
		{ QStringLiteral("message_reaction_enabled"), true },
		{ QStringLiteral("trigger_words"), QStringLiteral("meow") },
	};
	auto attempted = QJsonObject();
	auto writes = 0;
	auto accept = false;
	const auto save = [&](QJsonObject next) {
		attempted = next;
		++writes;
		return accept;
	};
	Attach(window, initial, save);
	ShowSettings(window);
	const auto dialog = window->findChild<QDialog*>();
	const auto second = QPointer<QWidget>(window->findChild<QWidget*>(QStringLiteral("cornerPet_2")));
	const auto selected = dialog->findChild<QComboBox*>(QStringLiteral("kittenIndex"));
	const auto count = dialog->findChild<QSpinBox*>(QStringLiteral("boykisser_count"));
	const auto width = dialog->findChild<QSpinBox*>(QStringLiteral("width_dp"));
	const auto enabled = dialog->findChild<QCheckBox*>(QStringLiteral("enabled"));
	selected->setCurrentIndex(1);
	const auto geometry = second->geometry();
	enabled->setChecked(false);
	count->setValue(1);
	width->setValue(200);
	Drain();
	assert(writes == 3 && enabled->isChecked() && count->value() == 2);
	assert(selected->count() == 2 && selected->currentIndex() == 1);
	assert(width->value() == 155 && second && second->geometry() == geometry);
	const auto messages = dialog->findChild<QCheckBox*>(QStringLiteral("message_reaction_enabled"));
	const auto words = dialog->findChild<QLineEdit*>(QStringLiteral("trigger_words"));
	messages->setChecked(false);
	assert(messages->isChecked() && words->isEnabled());
	words->setText(QStringLiteral("lost"));
	words->editingFinished();
	assert(words->text() == QStringLiteral("meow"));
	const auto idle = dialog->findChild<QComboBox*>(QStringLiteral("idle_gif_preset"));
	idle->setCurrentIndex(4);
	assert(writes == 6 && idle->currentIndex() == 2);
	dialog->findChild<QPushButton*>(QStringLiteral("resetPosition"))->click();
	assert(writes == 7 && second->geometry() == geometry);
	const auto from = second->mapToGlobal(QPoint(70, 90));
	const auto to = from - QPoint(60, 0);
	Mouse(second, QEvent::MouseButtonPress, from);
	Mouse(second, QEvent::MouseMove, to);
	assert(second->pos() != geometry.topLeft());
	Mouse(second, QEvent::MouseButtonRelease, to);
	assert(writes == 8 && second->geometry() == geometry);
	// A later successful edit must not contain any rejected changes.
	accept = true;
	width->setValue(200);
	auto expected = initial;
	expected.insert(QStringLiteral("width_dp_2"), QStringLiteral("200"));
	assert(writes == 9 && attempted == expected && second->width() == 200);
	Attach(window, attempted, save);
	assert(width->value() == 200 && second->width() == 200);
	Close();
	Drain();
}

void TestPicturesAndFlight(QWidget *window) {
	using namespace Plugins::CornerPet;
	auto temp = QTemporaryDir();
	assert(temp.isValid());
	auto saved = QJsonObject{
		{ QStringLiteral("idle_gif_enabled"), false },
		{ QStringLiteral("idle_meow_enabled"), false },
		{ QStringLiteral("sleep_enabled"), false },
	};
	auto writes = 0;
	auto accept = true;
	const auto save = [&](QJsonObject changes) {
		if (!accept) return false;
		saved = changes;
		++writes;
		return true;
	};
	Attach(window, saved, save);
	const auto pet = window->findChild<QWidget*>(QStringLiteral("cornerPet"));
	const auto rest = Snapshot(pet);
	const auto path = QStringLiteral("desktop_image_path");
	const auto load = [&](const QString &file) {
		saved.insert(path, file);
		Attach(window, saved, save);
	};
	const auto write = [&](const QString &name, const QByteArray &bytes) {
		auto file = QFile(temp.filePath(name));
		assert(file.open(QIODevice::WriteOnly));
		assert(file.write(bytes) == bytes.size());
		return file.fileName();
	};
	const auto png = temp.filePath(QStringLiteral("test.png"));
	auto image = QImage(48, 48, QImage::Format_ARGB32);
	image.fill(Qt::green);
	assert(image.save(png));
	const auto narrow = temp.filePath(QStringLiteral("narrow.png"));
	assert(image.scaled(24, 96).save(narrow));
	load(narrow);
	const auto hit = [&](QPoint at) { return window->childAt(pet->mapToParent(at)) == pet; };
	assert(hit({ 70, 70 }) && !hit({ 10, 70 }) && !hit({ 130, 70 }));
	saved.insert(QStringLiteral("width_dp"), 240);
	saved.insert(QStringLiteral("height_dp"), 80);
	load(png);
	// A square picture must stay square in a wide widget. Chat clicks outside
	// the displayed picture must still reach the underlying window.
	const auto wide = Snapshot(pet);
	assert(wide.pixelColor(120, 45) == QColor(Qt::green));
	assert(!wide.pixelColor(60, 45).alpha() && !hit({ 60, 45 }));
	assert(hit({ 90, 45 }) && hit({ 120, 15 }));
	saved.remove(QStringLiteral("width_dp"));
	saved.remove(QStringLiteral("height_dp"));
	const auto flat = temp.filePath(QStringLiteral("flat.png"));
	assert(image.scaled(120, 10).save(flat));
	load(flat);
	// For short images both gesture zones must be on the actual picture.
	assert(!hit({ 70, 71 }) && hit({ 70, 77 }) && hit({ 70, 83 }));
	const auto beforeStroke = pet->pos();
	Stroke(pet, { 70, 77 });
	assert(!writes && pet->pos() == beforeStroke && hit({ 70, 10 }));
	FireTimer(pet, 1250);
	assert(!hit({ 70, 10 }) && !hit({ 70, 71 }));
	load(png);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::green));
	ShowSettings(window);
	auto dialog = window->findChild<QDialog*>();
	const auto reset = dialog->findChild<QPushButton*>(QStringLiteral("resetPicture"));
	const auto choose = dialog->findChild<QPushButton*>(QStringLiteral("choosePicture"));
	const auto notice = dialog->findChild<QLabel*>(QStringLiteral("pictureUnavailable"));
	const auto watcher = dialog->findChild<QFileSystemWatcher*>();
	assert(!notice->isVisible());
	assert(watcher && watcher->files().contains(png));
	auto changed = QEventLoop();
	QObject::connect(watcher, &QFileSystemWatcher::fileChanged, &changed, &QEventLoop::quit);
	QTimer::singleShot(1500, &changed, &QEventLoop::quit);
	assert(QFile::remove(png));
	if (!notice->isVisible()) changed.exec();
	assert(notice->isVisible() && watcher->files().isEmpty());
	ShowSettings(window);
	assert(notice->isVisible() && !notice->text().isEmpty() && choose->isEnabled());
	assert(!pet->toolTip().isEmpty() && Snapshot(pet) == rest);
	assert(saved.value(path).toString() == png);
	// Re-selecting a repaired file must update the snapshot even if its path is unchanged.
	assert(image.save(png));
	const auto beforeRepair = writes;
	choose->click();
	const auto picker = dialog->findChild<QFileDialog*>();
	assert(picker);
	picker->fileSelected(png);
	picker->reject();
	Drain();
	assert(writes == beforeRepair && !notice->isVisible() && pet->toolTip().isEmpty());
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::green));
	accept = false;
	reset->click();
	assert(reset->isEnabled() && saved.value(path).toString() == png);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::green));
	accept = true;
	reset->click();
	assert(saved.value(path).toString().isEmpty() && Snapshot(pet) == rest);
	dialog->close();
	Drain();
	load(temp.filePath(QStringLiteral("missing.png")));
	assert(Snapshot(pet) == rest);
	ShowSettings(window);
	dialog = window->findChild<QDialog*>();
	assert(dialog->findChild<QLabel*>(QStringLiteral("pictureUnavailable"))->isVisible());
	dialog->close();
	Drain();
	load(write(QStringLiteral("bad.jpg"), QByteArray("not an image")));
	assert(Snapshot(pet) == rest);
	load(write(QStringLiteral("large.gif"), QByteArray(4194305, 'a')));
	assert(Snapshot(pet) == rest);
	const auto giant = temp.filePath(QStringLiteral("wide.png"));
	assert(image.scaled(2049, 2).save(giant));
	load(giant);
	assert(Snapshot(pet) == rest);
	// A synthetic red / blue GIF, one pixel per frame and 100 ms per frame.
	const auto header = QByteArray::fromHex("47494638396101000100800000ff00000000ff");
	const auto prefix = QByteArray::fromHex("21f904000a0000002c0000000001000100000202");
	const QByteArray red = prefix + QByteArray::fromHex("440100");
	const QByteArray blue = prefix + QByteArray::fromHex("4c0100");
	load(write(QStringLiteral("many.gif"), header + red.repeated(121) + ';'));
	assert(Snapshot(pet) == rest);
	load(write(QStringLiteral("pair.gif"), header + red + blue + ';'));
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::red));
	for (const auto timer : pet->findChildren<QTimer*>()) assert(!timer->isActive());
	const auto click = [&] {
		const auto center = pet->mapToGlobal(QPoint(70, 90));
		Mouse(pet, QEvent::MouseButtonPress, center);
		Mouse(pet, QEvent::MouseButtonRelease, center);
	};
	click();
	FireTimer(pet, 100);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::blue));
	FireTimer(pet, 1250);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::red));
	for (const auto timer : pet->findChildren<QTimer*>()) assert(!timer->isActive());
	click();
	FireTimer(pet, 100);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::blue));
	saved.insert(QStringLiteral("reduced_motion"), true);
	Attach(window, saved, save);
	assert(Snapshot(pet).pixelColor(70, 70) == QColor(Qt::red));
	FireTimer(pet, 1250);
	for (const auto timer : pet->findChildren<QTimer*>()) assert(!timer->isActive());

	auto flight = pet->findChild<QVariantAnimation*>(QStringLiteral("kittenFlight"));
	const auto drag = [&](int delay) { Drag(pet, QPoint(-45, 0), delay); };
	drag(1);
	assert(flight->state() == QAbstractAnimation::Stopped);
	saved.insert(QStringLiteral("reduced_motion"), false);
	load({});
	drag(400);
	assert(flight->state() == QAbstractAnimation::Stopped);
	const auto before = writes;
	drag(1);
	assert(flight->state() == QAbstractAnimation::Running && writes == before);
	const auto from = pet->x();
	flight->setCurrentTime(120);
	assert(pet->x() < from);
	flight->setCurrentTime(400);
	const auto wall = pet->x();
	flight->setCurrentTime(550);
	assert(pet->x() > wall && window->rect().contains(pet->geometry()));
	flight->setCurrentTime(flight->duration());
	assert(flight->state() == QAbstractAnimation::Stopped && writes == before + 1);
	assert(saved.value(QStringLiteral("pos_right_dp")).toInt() == window->width() - pet->x() - pet->width());
	saved.insert(QStringLiteral("throw_enabled"), false);
	Attach(window, saved, save);
	drag(1);
	assert(flight->state() == QAbstractAnimation::Stopped);
	Close();
	Drain();
}

void TestScale(QWidget *window) {
	using namespace Plugins::CornerPet;
	const auto name = QStringLiteral("cornerPet");
	auto saved = QJsonObject{
		{ QStringLiteral("width_dp"), QStringLiteral("150") },
		{ QStringLiteral("height_dp"), QStringLiteral("90") },
	};
	auto writes = 0;
	const auto save = [&](QJsonObject next) {
		saved = next;
		++writes;
		return true;
	};
	Attach(window, saved, save, 125, 1);
	auto pet = window->findChild<QWidget*>(name);
	const auto margin = [&] { return window->rect().bottomRight() - pet->geometry().bottomRight(); };
	assert(pet->size() == QSize(188, 113) && margin() == QPoint(20, 85));
	Drag(pet, QPoint(-31, -17), 400);
	const auto geometry = pet->geometry();
	assert(writes == 1 && margin() == QPoint(51, 102));
	assert(std::abs(saved.value(QStringLiteral("pos_right_dp")).toDouble() - 40.8) < 0.001);
	assert(std::abs(saved.value(QStringLiteral("pos_bottom_dp")).toDouble() - 81.6) < 0.001);
	Attach(window, saved, save, 150, 1);
	assert(pet->size() == QSize(225, 135) && margin() == QPoint(61, 122));
	Attach(window, saved, save, 125, 1);
	assert(pet->geometry() == geometry && writes == 1);
	Close();
	Drain();
	Attach(window, saved, save, 125, 1);
	pet = window->findChild<QWidget*>(name);
	assert(pet->geometry() == geometry && writes == 1);
	Throw(pet);
	const auto inFlight = pet->geometry();
	Attach(window, saved, save, 100, 1);
	Attach(window, saved, save, 125, 1);
	assert(pet->geometry() == inFlight && writes == 2);
	Close();
	Drain();
}

void TestResizeInMotion(QWidget *window) {
	using namespace Plugins::CornerPet;
	const auto original = window->size();
	auto saved = QJsonObject();
	auto writes = 0;
	const auto save = [&](QJsonObject next) {
		saved = next;
		++writes;
		return true;
	};
	Attach(window, saved, save, 125, 1);
	const auto pet = window->findChild<QWidget*>(QStringLiteral("cornerPet"));
	const auto flight = pet->findChild<QVariantAnimation*>(QStringLiteral("kittenFlight"));
	Throw(pet);
	const auto flying = pet->pos();
	window->resize(original + QSize(80, 60));
	assert(pet->pos() == flying && !writes);
	window->resize(370, 300);
	assert(window->rect().contains(pet->geometry()));
	const auto clamped = pet->pos();
	window->resize(original);
	flight->setCurrentTime(65);
	assert((pet->pos() - clamped).manhattanLength() < 12 && !writes);
	window->resize(original + QSize(80, 60));
	const auto stopped = pet->pos();
	window->hide();
	window->show();
	assert(writes == 1 && pet->pos() == stopped);
	const auto start = pet->mapToGlobal(QPoint(70, 120));
	const auto end = start + QPoint(35, 20);
	Mouse(pet, QEvent::MouseButtonPress, start, 1000);
	Mouse(pet, QEvent::MouseMove, end, 1010);
	window->resize(original);
	assert(writes == 1 && pet->pos() == stopped + QPoint(35, 20));
	Mouse(pet, QEvent::MouseButtonRelease, end, 1500);
	assert(writes == 2);
	const auto right = window->width() - pet->width() - pet->x();
	assert(qRound(saved.value(QStringLiteral("pos_right_dp")).toDouble() * 1.25) == right);
	Close();
	Drain();
}

void TestInterruptedMotion(QWidget *window) {
	using namespace Plugins::CornerPet;
	const auto name = QStringLiteral("cornerPet");
	const auto right = QStringLiteral("pos_right_dp");
	auto saved = QJsonObject();
	auto writes = 0;
	auto accepted = true;
	const auto save = [&](QJsonObject next) {
		++writes;
		if (accepted) saved = next;
		return accepted;
	};
	Attach(window, saved, save, 100, 1);
	auto pet = window->findChild<QWidget*>(name);
	Throw(pet);
	const auto hidden = pet->geometry();
	window->hide();
	assert(writes == 1 && saved.value(right).toInt() == window->width() - hidden.right() - 1);
	window->show();
	Drain();
	ShowSettings(window);
	const auto dialog = window->findChild<QDialog*>();
	Throw(pet);
	const auto duringEdit = pet->geometry();
	dialog->findChild<QCheckBox*>(QStringLiteral("idle_meow_enabled"))->setChecked(false);
	assert(writes == 2 && pet->geometry() == duringEdit);
	assert(saved.value(right).toInt() == window->width() - duringEdit.right() - 1);
	Throw(pet);
	dialog->findChild<QPushButton*>(QStringLiteral("resetPosition"))->click();
	assert(writes == 3 && !saved.contains(right));
	const auto original = pet->geometry();
	// The next window receives a copy of the settings made before the old window closes.
	auto second = QWidget();
	second.resize(window->size());
	second.show();
	Throw(pet);
	const auto transfer = pet->geometry();
	Attach(&second, saved, save, 100, 1);
	Drain();
	pet = second.findChild<QWidget*>(name);
	assert(pet->geometry() == transfer && writes == 4);
	accepted = false;
	Throw(pet);
	Attach(window, saved, save, 100, 1);
	Drain();
	pet = window->findChild<QWidget*>(name);
	assert(writes == 5 && pet->geometry() == transfer);
	accepted = true;
	// A different owner can start with identical settings. Never copy a pending
	// movement into it, even if both owners use the same Telegram window.
	auto other = saved;
	auto otherWrites = 0;
	const auto saveOther = [&](QJsonObject next) {
		other = next;
		++otherWrites;
		return true;
	};
	Throw(pet);
	Attach(window, other, saveOther, 100, 2);
	Drain();
	pet = window->findChild<QWidget*>(name);
	assert(writes == 6 && otherWrites == 0 && saved != other && pet->geometry() == transfer);
	Throw(pet);
	const auto closing = pet->geometry();
	Close();
	Close();
	Drain();
	assert(otherWrites == 1 && writes == 6);
	Attach(window, other, saveOther, 100, 2);
	pet = window->findChild<QWidget*>(name);
	assert(pet->geometry() == closing && closing != original);
	// Do not overwrite a newer snapshot from the same owner on a window change.
	Throw(pet);
	other.insert(right, 123);
	Attach(&second, other, saveOther, 100, 2);
	Drain();
	pet = second.findChild<QWidget*>(name);
	assert(otherWrites == 1 && second.width() - pet->geometry().right() - 1 == 123);
	const auto start = pet->mapToGlobal(QPoint(70, 90));
	Mouse(pet, QEvent::MouseButtonPress, start);
	Mouse(pet, QEvent::MouseMove, start - QPoint(37, 0));
	second.hide();
	assert(otherWrites == 2 && other.value(right).toInt() == 160);
	Close();
	Drain();
	// A save may synchronously close the session. Avoid a second save or stale access.
	Attach(window, {}, [&](QJsonObject) {
		++writes;
		Close();
		return true;
	}, 100, 3);
	pet = window->findChild<QWidget*>(name);
	ShowSettings(window);
	Throw(pet);
	window->findChild<QDialog*>()->findChild<QSpinBox*>(QStringLiteral("width_dp"))->setValue(160);
	Drain();
	assert(writes == 7 && !window->findChild<QWidget*>(name));
	Close();
}

} // namespace

int main(int argc, char *argv[]) {
	using namespace Plugins::CornerPet;
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	auto app = QApplication(argc, argv);
	auto window = QWidget();
	window.resize(720, 550);
	auto input = QLineEdit(&window);
	window.show();
	input.setFocus();
	Drain();
	// Offscreen platforms can leave the top-level window inactive.
	assert(window.focusWidget() == &input);
	auto saved = QJsonObject{
		{ QStringLiteral("unrelated"), 42 },
		{ QStringLiteral("reduced_motion"), true },
		{ QStringLiteral("idle_gif_enabled"), false },
		{ QStringLiteral("idle_meow_enabled"), false },
	};
	auto writes = 0;
	const auto save = [&](QJsonObject changes) {
		saved = changes;
		++writes;
		return true;
	};
	Attach(&window, saved, save);
	Attach(&window, saved, save);
	const auto name = QStringLiteral("cornerPet");
	auto pet = QPointer<QWidget>(window.findChild<QWidget*>(name));
	assert(pet && window.findChildren<QWidget*>(name).size() == 1);
	assert(pet->isVisible() && pet->size() == QSize(140, 140));
	assert(window.focusWidget() == &input && pet->focusPolicy() == Qt::NoFocus);
	assert(window.childAt(pet->pos()) != pet);
	assert(window.childAt(pet->geometry().center()) == pet);
	const auto rest = Snapshot(pet);
	assert(rest.pixelColor(70, 52).alpha() > 240);
	React(QStringLiteral("MEOW"));
	assert(Snapshot(pet) == rest);
	auto center = pet->mapToGlobal(QPoint(70, 85));
	Mouse(pet, QEvent::MouseButtonPress, center);
	Mouse(pet, QEvent::MouseButtonRelease, center);
	const auto meow = Snapshot(pet);
	assert(window.focusWidget() == &input && rest != meow && !writes);
	FireTimer(pet, 1250);
	assert(Snapshot(pet) == rest);

	Stroke(pet, { 70, 52 });
	const auto purr = Snapshot(pet);
	assert(purr != meow && purr != rest && !writes);
	FireTimer(pet, 1250);
	FireTimer(pet, 300000);
	const auto sleep = Snapshot(pet);
	assert(sleep != rest && sleep != meow && sleep != purr);
	for (const auto timer : pet->findChildren<QTimer*>()) assert(!timer->isActive());

	saved.insert(QStringLiteral("message_reaction_enabled"), true);
	saved.insert(QStringLiteral("react_own_messages"), false);
	saved.insert(QStringLiteral("trigger_words"), QStringLiteral("  мур , , kitten "));
	Attach(&window, saved, save);
	React(QStringLiteral("МУР!"));
	assert(Snapshot(pet) == sleep);
	const auto start = pet->pos();
	const auto destination = center - QPoint(100, 90);
	Mouse(pet, QEvent::MouseButtonPress, center);
	assert(Snapshot(pet) == rest);
	Mouse(pet, QEvent::MouseMove, destination);
	Mouse(pet, QEvent::MouseButtonRelease, destination);
	assert(writes == 1 && saved.value(QStringLiteral("unrelated")).toInt() == 42);
	assert(pet->pos() == start - QPoint(100, 90));
	assert(saved.value(QStringLiteral("pos_right_dp")).toInt() == 116);
	assert(saved.value(QStringLiteral("pos_bottom_dp")).toInt() == 158);
	window.resize(80, 70);
	Drain();
	assert(window.rect().contains(pet->geometry()));
	window.resize(720, 550);
	Drain();
	assert(pet->pos() == start - QPoint(100, 90));
	React(QStringLiteral("KITTEN"), true);
	React(QStringLiteral("cat"));
	assert(Snapshot(pet) == rest);
	React(QStringLiteral("МУР!"));
	assert(Snapshot(pet) == meow);
	window.hide();
	for (const auto timer : pet->findChildren<QTimer*>()) assert(!timer->isActive());
	window.show();
	Drain();

	ShowSettings(&window);
	ShowSettings(&window);
	auto dialog = QPointer<QDialog>(window.findChild<QDialog*>());
	assert(dialog && window.findChildren<QDialog*>().size() == 1);
	dialog->findChild<QSpinBox*>(QStringLiteral("boykisser_count"))->setValue(2);
	const auto secondName = QStringLiteral("cornerPet_2");
	auto second = QPointer<QWidget>(window.findChild<QWidget*>(secondName));
	assert(second && second->isVisible());
	dialog->findChild<QComboBox*>(QStringLiteral("kittenIndex"))->setCurrentIndex(1);
	dialog->findChild<QSpinBox*>(QStringLiteral("width_dp"))->setValue(160);
	dialog->findChild<QSpinBox*>(QStringLiteral("alpha_percent"))->setValue(40);
	assert(saved.value(QStringLiteral("width_dp_2")).toString() == QStringLiteral("160"));
	assert(second->width() == 160 && pet->width() == 140);
	const auto alpha = Snapshot(second).pixelColor(80, 52).alpha();
	assert(alpha >= 100 && alpha <= 103);
	auto toggle = dialog->findChild<QCheckBox*>(QStringLiteral("enabled"));
	toggle->setChecked(false);
	Drain();
	assert(!second && !pet);
	toggle->setChecked(true);
	pet = window.findChild<QWidget*>(name);
	assert(pet && pet->pos() == start - QPoint(100, 90));

	{
		auto alternate = QWidget();
		alternate.show();
		Attach(&alternate, saved, save);
		Drain();
		assert(!dialog && !pet && alternate.findChild<QWidget*>(name));
		ShowSettings(&window);
		dialog = window.findChild<QDialog*>();
		assert(dialog && dialog->isVisible());
	}
	Drain();
	assert(!dialog);
	React(QStringLiteral("kitten"));
	Close();
	Close();
	Attach(&window, {}, {});
	pet = window.findChild<QWidget*>(name);
	assert(pet && pet->isVisible());
	Close();
	Drain();
	assert(!pet && !window.findChild<QWidget*>(secondName));
	TestSaveFailure(&window);
	TestResizeInMotion(&window);
	TestPicturesAndFlight(&window);
	TestScale(&window);
	TestInterruptedMotion(&window);
}
