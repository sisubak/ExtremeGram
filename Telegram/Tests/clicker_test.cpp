#include "plugins/components/clicker.h"

#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <cassert>

int main(int argc, char **argv) {
	using namespace Plugins::Clicker;
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	auto app = QApplication(argc, argv);
	auto opened = 0, closed = 0, clicks = 0, resets = 0;
	auto bought = QString();
	auto photo = QString();
	const auto invoke = [&](const QString &action, const QJsonObject &payload) {
		if (action == QStringLiteral("close")) {
			++closed;
			return QJsonObject();
		} else if (action == QStringLiteral("open")) {
			++opened;
		} else if (action == QStringLiteral("click")) {
			++clicks;
			return QJsonObject{ { QStringLiteral("score"), QString::number(clicks) } };
		} else if (action == QStringLiteral("upgrade")) {
			bought = payload.value(QStringLiteral("id")).toString();
		} else if (action == QStringLiteral("image")) {
			assert(payload.size() == 1);
			photo = payload.value(QStringLiteral("image")).toString();
		} else if (action == QStringLiteral("reset")) {
			++resets;
		}
		return QJsonObject{
			{ QStringLiteral("image"), photo },
			{ QStringLiteral("score"), QString::number(clicks) },
			{ QStringLiteral("upgrades"), QJsonArray{ QJsonObject{
				{ QStringLiteral("id"), QStringLiteral("power") },
				{ QStringLiteral("cost"), QStringLiteral("1") },
				{ QStringLiteral("enabled"), true },
			} } },
		};
	};
	auto host = QWidget();
	Show(&host, invoke);
	Show(&host, invoke);
	const auto window = QPointer<QDialog>(host.findChild<QDialog*>());
	assert(window && window->isVisible() && opened == 1);
	window->findChild<QAbstractButton*>(QStringLiteral("clickerTarget"))->click();
	assert(clicks == 1);
	assert(window->findChild<QLabel*>(QStringLiteral("score"))->text() == QStringLiteral("1"));
	const auto select = [&](const QString &name) {
		for (const auto button : window->findChildren<QPushButton*>()) {
			if (button->isVisible() && button->text() == name) {
				button->click();
				return;
			}
		}
		assert(false);
	};
	select(QStringLiteral("Магазин"));
	select(QStringLiteral("1"));
	assert(bought == QStringLiteral("power"));
	select(QStringLiteral("Профиль"));
	const auto actions = window->findChild<QMenu*>()->actions();
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("private.png"));
	auto pixels = QImage(620, 480, QImage::Format_ARGB32);
	pixels.fill(Qt::blue);
	pixels.setText(QStringLiteral("file"), path);
	if (!pixels.save(path)) return 1;
	actions.front()->trigger();
	const auto dialog = window->findChild<QFileDialog*>();
	dialog->fileSelected(path);
	dialog->reject();
	const auto image = QImage::fromData(QByteArray::fromBase64(photo.toLatin1()), "PNG");
	assert(image.size() == QSize(256, 256) && image.textKeys().isEmpty());
	actions[1]->trigger();
	assert(photo.isEmpty());
	actions.back()->trigger();
	assert(resets == 0);
	window->findChild<QMessageBox*>()->reject();
	assert(resets == 0);
	actions.back()->trigger();
	select(QStringLiteral("Сбросить прогресс"));
	assert(resets == 1);
	window->reject();
	assert(closed == 1);
	Show(&host, invoke);
	QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	assert(!window && opened == 2 && closed == 1);
	Close();
	Close();
	QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	assert(closed == 2 && !host.findChild<QDialog*>());
}
