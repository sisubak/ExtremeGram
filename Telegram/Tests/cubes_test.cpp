#include "plugins/components/cubes.h"
#include "plugins/components/plugin_files.h"

#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <cassert>

namespace {

void Mouse(
		QWidget *target,
		QEvent::Type type,
		QPoint position,
		Qt::MouseButton button = Qt::LeftButton) {
	auto event = QMouseEvent(type, position, target->mapToGlobal(position),
		type == QEvent::MouseMove ? Qt::NoButton : button,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : button,
		Qt::NoModifier);
	QApplication::sendEvent(target, &event);
}

[[nodiscard]] QWidget *Overlay(QWidget &host) {
	return host.findChild<QWidget*>(QStringLiteral("cubesOverlay"));
}

void PickTexture(QWidget *layer, const QString &path) {
	layer->findChild<QPushButton*>(QStringLiteral("cubeTexture"))->click();
	const auto dialog = layer->findChild<QFileDialog*>();
	assert(dialog && dialog->isVisible());
	if (!path.isEmpty()) {
		dialog->fileSelected(path);
	}
	dialog->reject();
	QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void TestPersistence(QWidget &host, const QTemporaryDir &directory) {
	using namespace Plugins;
	const auto path = directory.filePath(QStringLiteral("settings.json"));
	const auto picture = directory.filePath(QStringLiteral("private-file-name.png"));
	const auto textureKey = QStringLiteral("cube_texture_png");
	const auto motionKey = QStringLiteral("cube_motion");
	const auto initial = QJsonObject{
		{ QStringLiteral("other"), 42 },
		{ motionKey, true },
	};
	const auto initialized = Files::SaveSettings(path, initial);
	assert(initialized);
	auto writable = true;
	auto writes = 0;
	const auto load = [&] { return Files::ReadSettings(path); };
	const auto save = [&](QJsonObject data) {
		++writes;
		return writable && Files::SaveSettings(path, data);
	};
	const auto colorAt = [&](QPoint center) {
		return host.grab(QRect(center, QSize(1, 1))).toImage().pixelColor(0, 0);
	};
	host.resize(820, 620);
	Cubes::Show(&host, true, load(), save);
	const auto layer = Overlay(host);
	const auto panel = layer->findChild<QWidget*>(QStringLiteral("cubePanel"));
	const auto motion = panel->findChild<QCheckBox*>();
	const auto add = panel->findChild<QPushButton*>(QStringLiteral("addCube"));
	const auto reset = panel->findChild<QPushButton*>(QStringLiteral("resetCubes"));
	assert(!motion->isChecked() && !writes);
	PickTexture(layer, {});
	PickTexture(layer, path);
	auto oversized = QImage(4097, 1, QImage::Format_RGB32);
	oversized.fill(Qt::green);
	const auto large = oversized.save(picture);
	assert(large);
	PickTexture(layer, picture);
	assert(!writes && !reset->isEnabled());
	auto image = QImage(680, 520, QImage::Format_RGB32);
	image.fill(Qt::red);
	image.setText(QStringLiteral("Author"), QStringLiteral("private metadata"));
	const auto red = image.save(picture);
	assert(red);
	auto original = QFile(picture);
	const auto opened = original.open(QIODevice::ReadWrite);
	assert(opened);
	const auto png = original.readAll();
	const auto padded = original.resize(8 * 1024 * 1024 + 1);
	assert(padded);
	original.close();
	PickTexture(layer, picture);
	assert(!writes && !reset->isEnabled());
	const auto trimmed = QFile::resize(picture, png.size());
	assert(trimmed);
	PickTexture(layer, picture);
	const auto stored = load();
	assert(writes == 1 && stored.value(motionKey).toBool());
	assert(!QJsonDocument(stored).toJson().contains("private"));
	const auto decoded = QImage::fromData(QByteArray::fromBase64(
		stored.value(textureKey).toString().toLatin1()), "PNG");
	assert(decoded.size() == QSize(384, 384) && decoded.textKeys().isEmpty());
	add->click();
	const auto first = layer->mask() - QRegion(panel->geometry());
	const auto center = first.boundingRect().center();
	assert(colorAt(center).red() > 115 && !colorAt(center).blue());
	image.fill(Qt::blue);
	const auto blue = image.save(picture);
	assert(blue);
	writable = false;
	Cubes::Show(&host, false, load(), save);
	motion->click();
	assert(motion->isChecked());
	Cubes::Show(&host, true, load(), save);
	reset->click();
	PickTexture(layer, picture);
	assert(writes == 4 && load() == stored && !motion->isChecked());
	assert(host.childAt(center) == layer && !colorAt(center).blue());
	writable = true;
	PickTexture(layer, picture);
	add->click();
	const auto second = layer->mask() - first - QRegion(panel->geometry());
	assert(!colorAt(center).blue() && colorAt(second.boundingRect().center()).blue() > 115);
	Cubes::Close();
	const auto removed = QFile::remove(picture);
	assert(removed);
	Cubes::Show(&host, false, load(), save);
	const auto reopened = Overlay(host);
	const auto toggle = reopened->findChild<QCheckBox*>();
	assert(toggle->isChecked());
	toggle->click();
	assert(!load().value(motionKey).toBool());
	reopened->findChild<QPushButton*>(QStringLiteral("addCube"))->click();
	assert(colorAt(center).blue() > 115 && !colorAt(center).red());
	reopened->findChild<QPushButton*>(QStringLiteral("resetCubes"))->click();
	auto expected = initial;
	expected.insert(motionKey, false);
	assert(load() == expected);
	Cubes::Close();
	Cubes::Show(&host, false, load(), save);
	assert(!Overlay(host)->findChild<QCheckBox*>()->isChecked());
	assert(!Overlay(host)->findChild<QPushButton*>(QStringLiteral("resetCubes"))->isEnabled());
	for (const auto &broken : {
			QStringLiteral("!"),
			QString::fromLatin1(png.toBase64()),
			QString(950000, QLatin1Char('a')) }) {
		auto corrupted = expected;
		corrupted.insert(textureKey, broken);
		const auto corruptedSaved = Files::SaveSettings(path, corrupted);
		assert(corruptedSaved);
		Cubes::Show(&host, false, load(), save);
		assert(Overlay(host)->findChild<QPushButton*>(QStringLiteral("cubeTexture"))->icon().isNull());
		Overlay(host)->findChild<QPushButton*>(QStringLiteral("resetCubes"))->click();
		assert(load() == expected);
	}
	Cubes::Close();
}

void TestComposeArea(QWidget &host) {
	using namespace Plugins::Cubes;
	host.resize(820, 620);
	auto input = QLineEdit(&host);
	input.setGeometry(0, host.height() - 75, host.width(), 75);
	input.show();
	host.activateWindow();
	QApplication::processEvents();
	input.setFocus();
	assert(input.hasFocus());
	Show(&host, false, { { QStringLiteral("cube_motion"), true } });
	const auto layer = Overlay(host);
	const auto panel = layer->findChild<QWidget*>(QStringLiteral("cubePanel"));
	const auto add = panel->findChild<QPushButton*>(QStringLiteral("addCube"));
	const auto timer = layer->findChild<QTimer*>(QString(), Qt::FindDirectChildrenOnly);
	Mouse(add, QEvent::MouseButtonPress, add->rect().center());
	Mouse(add, QEvent::MouseButtonRelease, add->rect().center());
	assert(timer->isActive());
	for (auto i = 0; i != 400 && timer->isActive(); ++i) {
		QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
	}
	assert(!timer->isActive());
	assert(!layer->mask().intersects(input.geometry()));
	const auto cube = (layer->mask() - QRegion(panel->geometry())).boundingRect().center();
	assert(host.childAt(cube.x(), input.y() + 5) == &input);
	assert(input.hasFocus());
	for (const auto button : panel->findChildren<QAbstractButton*>()) {
		assert(button->focusPolicy() == Qt::TabFocus);
	}
	const auto handle = panel->findChild<QLabel*>();
	const auto start = handle->rect().center();
	Mouse(handle, QEvent::MouseButtonPress, start);
	Mouse(handle, QEvent::MouseMove, start + QPoint(-230, host.height()));
	Mouse(handle, QEvent::MouseButtonRelease, start);
	assert(panel->geometry().bottom() == input.y() - 1);
	panel->findChild<QToolButton*>()->click();
	Mouse(layer, QEvent::MouseButtonPress, cube);
	Mouse(layer, QEvent::MouseMove, cube - QPoint(0, 130));
	assert(!timer->isActive());
	auto deactivate = QEvent(QEvent::WindowDeactivate);
	QApplication::sendEvent(&host, &deactivate);
	assert(timer->isActive());
	Mouse(layer, QEvent::MouseButtonPress, layer->mask().boundingRect().center());
	Mouse(layer, QEvent::MouseMove, input.geometry().center());
	assert(layer->mask().boundingRect().bottom() > input.y() - 50);
	assert(!layer->mask().intersects(input.geometry()));
	Mouse(layer, QEvent::MouseButtonRelease, input.geometry().center());
	host.resize(640, 395);
	input.move(0, host.height() - 75);
	assert(!layer->mask().intersects(input.geometry()));
	Close();
}

void TestCancelledDrag(QWidget &host) {
	using namespace Plugins::Cubes;
	Show(&host, true);
	const auto layer = Overlay(host);
	layer->findChild<QPushButton*>(QStringLiteral("addCube"))->click();
	layer->findChild<QToolButton*>()->click();
	const auto center = layer->mask().boundingRect().center();
	for (const auto type : { QEvent::WindowDeactivate, QEvent::UngrabMouse }) {
		Mouse(layer, QEvent::MouseButtonPress, center);
		assert(layer->cursor().shape() == Qt::ClosedHandCursor);
		auto cancel = QEvent(type);
		QApplication::sendEvent(layer, &cancel);
		assert(layer->cursor().shape() != Qt::ClosedHandCursor);
	}
	Mouse(layer, QEvent::MouseButtonPress, center, Qt::RightButton);
	assert(layer->isHidden());
	Close();
}

void TestDragContacts(QWidget &host, bool animated) {
	using namespace Plugins::Cubes;
	host.resize(820, 620);
	Show(&host, !animated, { { QStringLiteral("cube_motion"), true } });
	const auto layer = Overlay(host);
	const auto panel = layer->findChild<QWidget*>(QStringLiteral("cubePanel"));
	const auto add = panel->findChild<QPushButton*>(QStringLiteral("addCube"));
	const auto timer = layer->findChild<QTimer*>(QString(), Qt::FindDirectChildrenOnly);
	const auto radius = 4 * layer->fontMetrics().height();
	add->click();
	const auto first = (layer->mask() - QRegion(panel->geometry())).boundingRect().center();
	add->click();
	panel->findChild<QToolButton*>()->click();
	const auto edge = layer->mask().boundingRect().right();
	const auto second = first + QPoint(int(1.6 * radius), 0);
	// Stop the neighbour's initial spin, then simulate a sleeping scene.
	Mouse(layer, QEvent::MouseButtonPress, second);
	Mouse(layer, QEvent::MouseButtonRelease, second);
	timer->stop();
	Mouse(layer, QEvent::MouseButtonPress, first);
	Mouse(layer, QEvent::MouseMove, first + QPoint(radius / 2, 0));
	assert(layer->mask().boundingRect().right() > edge + radius / 5);
	assert(timer->isActive() == animated);
	// One large mouse event must push the neighbour along the entire path.
	const auto target = first + QPoint(4 * radius, 0);
	Mouse(layer, QEvent::MouseMove, target);
	assert(layer->mask().boundingRect().right() > target.x() + radius);
	Mouse(layer, QEvent::MouseButtonRelease, target);
	Mouse(layer, QEvent::MouseButtonPress, target, Qt::RightButton);
	assert(timer->isActive() == animated);
	if (animated) {
		const auto before = layer->mask();
		QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
		const auto after = layer->mask();
		assert(after.boundingRect().center().x() > before.boundingRect().center().x());
		// The impact rotates the formerly stationary neighbour as well.
		assert(before.translated(-before.boundingRect().topLeft())
			!= after.translated(-after.boundingRect().topLeft()));
	}
	Close();
}

void TestLiftStack(QWidget &host) {
	using namespace Plugins::Cubes;
	host.resize(820, 800);
	Show(&host, true);
	const auto layer = Overlay(host);
	const auto panel = layer->findChild<QWidget*>(QStringLiteral("cubePanel"));
	const auto add = panel->findChild<QPushButton*>(QStringLiteral("addCube"));
	const auto timer = layer->findChild<QTimer*>(QString(), Qt::FindDirectChildrenOnly);
	const auto radius = 4 * layer->fontMetrics().height();
	const auto step = int(1.6 * radius);
	add->click();
	const auto first = (layer->mask() - QRegion(panel->geometry())).boundingRect().center();
	add->click();
	add->click();
	panel->findChild<QToolButton*>()->click();
	// Arrange three cubes vertically without crossing the other cubes.
	const auto stack = [&](int x, int y) {
		Mouse(layer, QEvent::MouseButtonPress, first + QPoint(x, 0));
		Mouse(layer, QEvent::MouseMove, first + QPoint(x, y));
		Mouse(layer, QEvent::MouseMove, first + QPoint(0, y));
		Mouse(layer, QEvent::MouseButtonRelease, first + QPoint(0, y));
	};
	stack(-step, 2 * step);
	stack(step, step);
	const auto top = layer->mask().boundingRect().top();
	const auto bottom = first + QPoint(0, 2 * step);
	Mouse(layer, QEvent::MouseButtonPress, bottom);
	Mouse(layer, QEvent::MouseMove, bottom - QPoint(0, radius));
	assert(layer->mask().boundingRect().top() < top - radius / 5);
	assert(!timer->isActive());
	Mouse(layer, QEvent::MouseButtonRelease, bottom - QPoint(0, radius));
	Close();
}

} // namespace

int main(int argc, char **argv) {
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	auto app = QApplication(argc, argv);
	QLocale::setDefault(QLocale(QLocale::English));
	using namespace Plugins::Cubes;
	Close();
	Show(nullptr);
	auto host = QWidget();
	host.resize(820, 620);
	host.show();
	Show(&host, true);
	app.processEvents();
	const auto layer = QPointer<QWidget>(Overlay(host));
	assert(layer && layer->isVisible());
	assert(!host.childAt(1, 1));
	const auto title = layer->findChild<QLabel*>();
	const auto panel = title->parentWidget();
	const auto motion = panel->findChild<QCheckBox*>();
	const auto hide = panel->findChild<QToolButton*>();
	const auto timer = layer->findChild<QTimer*>(QString(), Qt::FindDirectChildrenOnly);
	assert(!motion->isChecked() && !timer->isActive());
	const auto button = [&](QString name) -> QPushButton* {
		for (const auto item : panel->findChildren<QPushButton*>()) {
			if (item->text() == name) {
				return item;
			}
		}
		return nullptr;
	};
	const auto add = button(QStringLiteral("Add cube"));
	const auto reset = button(QStringLiteral("Reset"));
	const auto texture = button(QStringLiteral("Texture…"));
	assert(add && reset && texture && !reset->isEnabled());
	const auto position = panel->pos();
	const auto handle = title->rect().center();
	const auto shift = QPoint(-25, 12);
	Mouse(title, QEvent::MouseButtonPress, handle);
	Mouse(title, QEvent::MouseMove, handle + shift);
	Mouse(title, QEvent::MouseButtonRelease, handle);
	assert(panel->pos() == position + shift);

	add->click();
	assert(!timer->isActive() && reset->isEnabled());
	hide->click();
	assert(layer->isVisible() && panel->isHidden());
	const auto cube = layer->mask().boundingRect().center();
	assert(host.childAt(cube) == layer);
	const auto target = QPoint(160, 330);
	Mouse(layer, QEvent::MouseButtonPress, cube);
	Mouse(layer, QEvent::MouseMove, target);
	Mouse(layer, QEvent::MouseButtonRelease, target);
	assert(!host.childAt(cube) && host.childAt(target) == layer);
	assert(!timer->isActive());
	const auto before = host.grab().toImage();
	auto palette = host.palette();
	palette.setColor(QPalette::Window, QColor(30, 35, 46));
	palette.setColor(QPalette::Highlight, QColor(124, 74, 200));
	host.setPalette(palette);
	assert(host.grab().toImage() != before);
	Mouse(layer, QEvent::MouseButtonPress, target, Qt::RightButton);
	assert(layer->isHidden() && !host.childAt(target));
	Show(&host);
	assert(Overlay(host) == layer && panel->isVisible());

	auto directory = QTemporaryDir();
	assert(directory.isValid());
	const auto path = directory.filePath(QStringLiteral("texture.png"));
	auto image = QImage(680, 520, QImage::Format_RGB32);
	image.fill(Qt::red);
	const auto saved = image.save(path);
	assert(saved);
	PickTexture(layer, path);
	assert(!texture->icon().isNull());
	add->click();
	hide->click();
	const auto center = layer->mask().boundingRect().center();
	const auto color = host.grab(QRect(center, QSize(1, 1))).toImage().pixelColor(0, 0);
	assert(color.red() > 115 && color.green() == 0 && color.blue() == 0);
	Show(&host);
	reset->click();
	assert(!reset->isEnabled() && texture->icon().isNull());
	motion->setChecked(true);
	for (auto i = 0; i != 10; ++i) {
		add->click();
	}
	assert(!add->isEnabled() && timer->isActive());
	assert(title->text().endsWith(QStringLiteral("8/8")));
	host.hide();
	assert(!timer->isActive());
	host.show();
	assert(timer->isActive());
	host.resize(420, 395);
	assert(host.rect().contains(layer->mask().boundingRect()));
	const auto initial = layer->mask();
	for (auto i = 0; i != 400 && timer->isActive(); ++i) {
		QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
	}
	assert(!timer->isActive() && initial != layer->mask());
	assert(host.rect().contains(layer->mask().boundingRect()));
	reset->click();
	assert(!timer->isActive() && layer->mask().boundingRect() == panel->geometry());
	add->click();
	Show(&host, true);
	assert(!timer->isActive());
	{
		auto second = QWidget();
		second.show();
		Show(&second);
		assert(!layer && Overlay(second));
	}
	Close();
	Show(&host);
	Close();
	assert(!Overlay(host));
	TestPersistence(host, directory);
	TestDragContacts(host, false);
	TestDragContacts(host, true);
	TestLiftStack(host);
	TestComposeArea(host);
	TestCancelledDrag(host);
}
