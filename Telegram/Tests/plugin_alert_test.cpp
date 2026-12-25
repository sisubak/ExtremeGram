#include "plugins/components/plugin_alert.h"

#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <cassert>

namespace {

using Plugins::Alert::Show;

void Drain() {
	QCoreApplication::processEvents();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void Key(int key) {
	const auto target = QApplication::focusWidget();
	assert(target != nullptr);
	auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
	QApplication::sendEvent(target, &event);
}

void Outside(QWidget *alert) {
	auto event = QMouseEvent(QEvent::MouseButtonPress, QPointF(1, 1), QPointF(1, 1),
		Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(alert, &event);
}

QPushButton *Button(QWidget *alert, const QString &name) {
	for (const auto button : alert->findChildren<QPushButton*>()) {
		if (button->accessibleName() == name) {
			return button;
		}
	}
	return nullptr;
}

QJsonObject Example() {
	return {
		{ QStringLiteral("title"), QStringLiteral("Выберите язык перевода") },
		{ QStringLiteral("message"), QStringLiteral("Перевод появится под сообщением в этом чате.") },
		{ QStringLiteral("positive"), QStringLiteral("Готово") },
		{ QStringLiteral("negative"), QStringLiteral("Отмена") },
		{ QStringLiteral("neutral"), QStringLiteral("Сбросить") },
		{ QStringLiteral("items"), QJsonArray{
			QStringLiteral("Английский"), QStringLiteral("Испанский"), QStringLiteral("Немецкий") } },
	};
}

void Actions(QWidget *parent, QLineEdit *previous) {
	const auto id = QStringLiteral("translate.demo");
	const auto options = Example();
	const auto cases = QList<QPair<QString, int>>{
		{ QStringLiteral("Готово"), -1 }, { QStringLiteral("Отмена"), -2 },
		{ QStringLiteral("Сбросить"), -3 }, { QStringLiteral("Английский"), 0 },
		{ QStringLiteral("Немецкий"), 2 },
	};
	for (const auto &[label, answer] : cases) {
		auto calls = QList<int>();
		previous->setFocus();
		auto alert = QPointer<QWidget>(Show(parent, id, options, [&](int value) {
			calls.push_back(value);
		}));
		Drain();
		assert(alert && alert->isVisible() && alert->parentWidget() == parent);
		assert(!alert->isWindow() && alert->geometry() == parent->rect());
		assert(calls.isEmpty());
		const auto source = alert->findChild<QLabel*>(QStringLiteral("pluginOwner"));
		assert(source && source->isVisible() && source->text().contains(id));
		const auto button = Button(alert, label);
		assert(button && button->isVisible());
		button->click();
		assert(!alert->isVisible());
		alert->close();
		Drain();
		assert(!alert && calls == QList<int>{ answer });
		assert(parent->focusWidget() == previous);
	}
}

void Cancellation(QWidget *parent) {
	auto calls = QList<int>();
	const auto done = [&](int value) { calls.push_back(value); };
	const auto id = QStringLiteral("demo");
	auto options = Example();
	options.insert(QStringLiteral("cancelable"), false);
	auto alert = QPointer<QWidget>(Show(parent, id, options, done));
	Drain();
	Key(Qt::Key_Escape);
	Outside(alert);
	assert(alert->isVisible() && calls.isEmpty());
	assert(!alert->findChild<QPushButton*>(QStringLiteral("pluginDismiss")));
	alert->close();
	Drain();
	assert(!alert && calls == QList<int>{ -4 });
	for (auto i = 0; i != 3; ++i) {
		calls.clear();
		alert = Show(parent, id, Example(), done);
		Drain();
		if (i == 0) {
			Key(Qt::Key_Tab);
			Key(Qt::Key_Escape);
		} else if (i == 1) {
			Outside(alert);
		} else {
			alert->findChild<QPushButton*>(QStringLiteral("pluginDismiss"))->click();
		}
		Drain();
		assert(!alert && calls == QList<int>{ -4 });
	}
	calls.clear();
	alert = Show(parent, id, { { QStringLiteral("cancelable"), false } }, done);
	Drain();
	Key(Qt::Key_Tab);
	Key(Qt::Key_Return);
	Drain();
	assert(!alert && calls == QList<int>{ -4 });
	calls.clear();
	const auto temporary = new QWidget(parent);
	alert = Show(temporary, id, options, done);
	delete temporary;
	assert(!alert && calls == QList<int>{ -4 });
	calls.clear();
	alert = Show(nullptr, id, options, done);
	assert(!alert && calls == QList<int>{ -4 });
}

void PlainTextAndKeyboard(QWidget *parent) {
	auto calls = QList<int>();
	const auto title = QStringLiteral("<b>Example & text</b>");
	const auto message = QStringLiteral("<img src='missing'>\n<a href='about:blank'>Text</a>");
	const auto label = QStringLiteral("A & B");
	const auto options = QJsonObject{
		{ QStringLiteral("title"), title }, { QStringLiteral("message"), message },
		{ QStringLiteral("items"), QJsonArray{ QStringLiteral("A"), false, QString(), label } },
		{ QStringLiteral("cancelable"), false },
	};
	auto alert = QPointer<QWidget>(Show(parent, QStringLiteral("plain"), options,
		[&](int answer) { calls.push_back(answer); }));
	Drain();
	auto labels = QStringList();
	for (const auto text : alert->findChildren<QLabel*>()) {
		assert(text->textFormat() == Qt::PlainText && !text->openExternalLinks());
		assert(text->textInteractionFlags() == Qt::NoTextInteraction);
		labels.push_back(text->text());
	}
	assert(labels.contains(title) && labels.contains(message));
	const auto button = Button(alert, label);
	assert(button && button->shortcut().isEmpty());
	assert(button->text() == QStringLiteral("A && B"));
	Key(Qt::Key_Tab);
	assert(Button(alert, QStringLiteral("A"))->hasFocus());
	Key(Qt::Key_Tab);
	assert(button->hasFocus());
	Key(Qt::Key_Tab);
	assert(Button(alert, QStringLiteral("A"))->hasFocus());
	Key(Qt::Key_Up);
	assert(button->hasFocus());
	Key(Qt::Key_Enter);
	Drain();
	assert(!alert && calls == QList<int>{ 3 });
}

void LongContent(QWidget *parent) {
	const auto id = QString(128, QLatin1Char('W'));
	auto items = QJsonArray();
	for (auto i = 0; i < 160; ++i) {
		items.push_back(QString::number(i));
	}
	auto options = Example();
	options.insert(QStringLiteral("title"), QString(500, QLatin1Char('x')));
	options.insert(QStringLiteral("message"), QString(18000, QLatin1Char('Y')));
	options.insert(QStringLiteral("items"), items);
	options.insert(QStringLiteral("neutral"), QString(500, QLatin1Char('x')));
	auto calls = QList<int>();
	auto alert = QPointer<QWidget>(Show(parent, id, options,
		[&](int answer) { calls.push_back(answer); }));
	parent->resize(340, 420);
	Drain();
	assert(alert->geometry() == parent->rect());
	const auto source = alert->findChild<QLabel*>(QStringLiteral("pluginOwner"));
	assert(source->text().endsWith(id) && source->height() > source->fontMetrics().height());
	const auto scroll = alert->findChild<QScrollArea*>();
	assert(scroll && scroll->height() > 0 && scroll->verticalScrollBar()->maximum() > 0);
	const auto labels = scroll->findChildren<QLabel*>();
	assert(labels.size() == 2 && labels[0]->text().size() == 256 && labels[1]->text().size() == 8192);
	assert(labels[1]->height() > 10 * labels[1]->fontMetrics().height());
	assert(scroll->findChildren<QPushButton*>().size() == 128);
	assert(!Button(alert, QStringLiteral("128")));
	Key(Qt::Key_PageDown);
	assert(scroll->verticalScrollBar()->value() > 0);
	const auto last = Button(alert, QStringLiteral("127"));
	last->setFocus();
	Drain();
	assert(scroll->viewport()->rect().contains(last->mapTo(scroll->viewport(), last->rect().center())));
	Key(Qt::Key_Up);
	assert(Button(alert, QStringLiteral("126"))->hasFocus());
	Key(Qt::Key_Down);
	assert(last->hasFocus());
	Key(Qt::Key_Return);
	Drain();
	assert(!alert && calls == QList<int>{ 127 });
}

void Theme(QWidget *parent) {
	parent->resize(740, 600);
	const auto alert = Show(parent, QStringLiteral("translate.demo"), Example(), {});
	for (const auto dark : { false, true }) {
		auto palette = parent->palette();
		palette.setColor(QPalette::Window, dark ? Qt::black : Qt::white);
		parent->setPalette(palette);
		Drain();
		const auto card = alert->findChild<QFrame*>(QStringLiteral("pluginCard"));
		const auto image = card->grab().toImage();
		const auto background = image.pixelColor(image.width() / 2, 5);
		assert((background.lightness() < 128) == dark);
		const auto owner = alert->findChild<QLabel*>(QStringLiteral("pluginOwner"));
		assert(qAbs(owner->palette().windowText().color().lightness() - background.lightness()) > 75);
	}
	alert->close();
	Drain();
}

} // namespace

int main(int argc, char *argv[]) {
	auto application = QApplication(argc, argv);
	auto parent = QWidget();
	parent.resize(800, 620);
	auto previous = QLineEdit(&parent);
	parent.show();
	Drain();
	Actions(&parent, &previous);
	Cancellation(&parent);
	PlainTextAndKeyboard(&parent);
	LongContent(&parent);
	Theme(&parent);
	return 0;
}
