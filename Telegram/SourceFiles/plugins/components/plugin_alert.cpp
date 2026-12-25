/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/components/plugin_alert.h"

#include <QtCore/QJsonArray>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QtMath>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QTextLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <utility>

namespace Plugins::Alert {
namespace {

constexpr auto kDismiss = -4;
constexpr auto kMaxItems = 128;

QString Bounded(QString text, int limit, bool multiline = false) {
	if (text.size() > limit) {
		text.truncate(limit - 1);
		if (text.at(text.size() - 1).isHighSurrogate()) {
			text.chop(1);
		}
		text += QChar(0x2026);
	}
	return multiline ? text.trimmed() : text.simplified();
}

// Keep each paragraph plain and wrap even a single long word (including IDs).
class Paragraph final : public QLabel {
public:
	Paragraph(QWidget *parent, const QString &value, int extra, QFont::Weight weight)
	: QLabel(parent) {
		setTextFormat(Qt::PlainText);
		setTextInteractionFlags(Qt::NoTextInteraction);
		setText(value);
		auto f = font();
		f.setPixelSize(qMax(13, fontInfo().pixelSize()) + extra);
		f.setWeight(weight);
		setFont(f);
		_layout.setFont(f);
		_layout.setText(QString(value).replace(QChar::fromLatin1('\n'), QChar::LineSeparator));
		auto option = QTextOption();
		option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
		_layout.setTextOption(option);
	}

	int place(int x, int y, int width) {
		auto height = 0;
		_layout.beginLayout();
		for (auto line = _layout.createLine(); line.isValid(); line = _layout.createLine()) {
			line.setLineWidth(width);
			line.setPosition(QPointF(0, height));
			height += qCeil(line.height());
		}
		_layout.endLayout();
		setGeometry(x, y, width, height);
		return height;
	}

private:
	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		p.setPen(palette().windowText().color());
		_layout.draw(&p, QPointF());
	}

	QTextLayout _layout;
};

class Panel final : public QWidget {
public:
	Panel(
		QWidget *parent,
		const QString &pluginId,
		const QJsonObject &options,
		std::function<void(int)> done);
	~Panel() override {
		complete(kDismiss);
	}

private:
	void complete(int answer);
	QPushButton *button(QWidget *parent, const QString &text, int answer);
	void applyTheme();
	void layoutPanel();
	void paintEvent(QPaintEvent *) override;
	void resizeEvent(QResizeEvent *) override;
	void closeEvent(QCloseEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *object, QEvent *event) override;
	bool focusNextPrevChild(bool next) override;

	std::function<void(int)> _done;
	const bool _cancelable;
	int _answer = kDismiss;
	QPointer<QWidget> _previous;
	QFrame *_card = new QFrame(this);
	Paragraph *_source = nullptr;
	QPushButton *_close = nullptr;
	QScrollArea *_scroll = new QScrollArea(_card);
	QWidget *_body = new QWidget();
	Paragraph *_title = nullptr;
	Paragraph *_message = nullptr;
	QList<QPushButton*> _items;
	QList<QPushButton*> _actions;
	QList<QPushButton*> _focus;
};

Panel::Panel(
	QWidget *parent,
	const QString &pluginId,
	const QJsonObject &options,
	std::function<void(int)> done)
: QWidget(parent)
, _done(std::move(done))
, _cancelable(options.value(QStringLiteral("cancelable")).toBool(true))
, _previous(parent->focusWidget()) {
	setAttribute(Qt::WA_DeleteOnClose);
	setAttribute(Qt::WA_NoMousePropagation);
	setFocusPolicy(Qt::StrongFocus);
	_card->setObjectName(QStringLiteral("pluginCard"));
	const auto russian = QLocale().language() == QLocale::Russian;
	const auto close = russian ? QStringLiteral("Закрыть") : QStringLiteral("Close");
	const auto owner = (russian ? QStringLiteral("Плагин  ·  ") : QStringLiteral("Plugin  ·  "))
		+ Bounded(pluginId, 128);
	_source = new Paragraph(_card, owner, 0, QFont::DemiBold);
	_source->setObjectName(QStringLiteral("pluginOwner"));
	setAccessibleName(owner);
	if (_cancelable) {
		_close = button(_card, QStringLiteral("×"), kDismiss);
		_close->setObjectName(QStringLiteral("pluginDismiss"));
		_close->setAccessibleName(close);
	}
	_scroll->setWidget(_body);
	_scroll->setFrameShape(QFrame::NoFrame);
	_scroll->setFocusPolicy(Qt::NoFocus);
	_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	_scroll->viewport()->setAutoFillBackground(false);
	_body->setAutoFillBackground(false);
	const auto title = Bounded(options.value(QStringLiteral("title")).toString(), 256);
	const auto message = Bounded(options.value(QStringLiteral("message")).toString(), 8192, true);
	if (!title.isEmpty()) {
		_title = new Paragraph(_body, title, 5, QFont::DemiBold);
	}
	if (!message.isEmpty()) {
		_message = new Paragraph(_body, message, 1, QFont::Normal);
	}
	const auto items = options.value(QStringLiteral("items")).toArray();
	for (auto i = 0; i < items.size() && i < kMaxItems; ++i) {
		const auto label = Bounded(items.at(i).toString(), 256);
		if (!label.isEmpty()) {
			_items.push_back(button(_body, label, i));
		}
	}
	const auto add = [&](const QString &name, int value) {
		const auto label = Bounded(options.value(name).toString(), 64);
		if (!label.isEmpty()) {
			_actions.push_back(button(_card, label, value));
		}
	};
	add(QStringLiteral("neutral"), -3);
	add(QStringLiteral("negative"), -2);
	add(QStringLiteral("positive"), -1);
	if (_actions.isEmpty() && _items.isEmpty()) {
		_actions.push_back(button(_card, close, kDismiss));
	}
	applyTheme();
	setGeometry(parent->rect());
	parent->installEventFilter(this);
}

QPushButton *Panel::button(QWidget *parent, const QString &text, int answer) {
	const auto result = new QPushButton(parent);
	result->setAccessibleName(text);
	result->setAutoDefault(false);
	result->setCursor(Qt::PointingHandCursor);
	result->setObjectName(answer >= 0 ? QStringLiteral("pluginItem")
		: answer == -1 ? QStringLiteral("pluginPositive") : QStringLiteral("pluginAction"));
	result->installEventFilter(this);
	connect(result, &QPushButton::clicked, this, [=, this] {
		_answer = answer;
		close();
	});
	_focus.push_back(result);
	return result;
}

void Panel::complete(int answer) {
	if (auto done = std::exchange(_done, {})) {
		done(answer);
	}
}

void Panel::closeEvent(QCloseEvent *event) {
	event->accept();
	if (_previous && _previous->isVisible() && parentWidget()->isAncestorOf(_previous)) {
		_previous->setFocus(Qt::OtherFocusReason);
	}
	complete(_answer);
}

void Panel::applyTheme() {
	const auto dark = parentWidget()->palette().window().color().lightness() < 128;
	_card->setStyleSheet(QStringLiteral(
		"QFrame#pluginCard { background: %1; border-radius: 17px; }"
		"QLabel { color: %2; background: transparent; }"
		"QLabel#pluginOwner { color: %3; }"
		"QScrollArea { background: transparent; }"
		"QPushButton { background: %4; color: %2; border: 2px solid transparent;"
		" border-radius: 9px; font-weight: 500; }"
		"QPushButton#pluginItem { text-align: left; padding-left: 11px; }"
		"QPushButton#pluginDismiss { font-size: 19px; border-radius: 15px; }"
		"QPushButton:hover { background: %5; }"
		"QPushButton:focus { border-color: %3; }"
		"QPushButton#pluginPositive { color: white; background: #1269ad; }"
		"QPushButton#pluginPositive:hover { background: #075b9b; }"
		"QPushButton#pluginPositive:focus { border-color: #87d8ff; }"
		"QPushButton:pressed { background: %3; color: %1; }")
		.arg(dark ? QStringLiteral("#202b38") : QStringLiteral("#ffffff"),
			dark ? QStringLiteral("#f2f6fa") : QStringLiteral("#192635"),
			dark ? QStringLiteral("#81cbff") : QStringLiteral("#1269ad"),
			dark ? QStringLiteral("#2e3c4d") : QStringLiteral("#eef3f8"),
			dark ? QStringLiteral("#394c60") : QStringLiteral("#e0eaf4")));
}

void Panel::paintEvent(QPaintEvent *) {
	auto p = QPainter(this);
	p.fillRect(rect(), QColor(8, 16, 28, 116));
}

void Panel::resizeEvent(QResizeEvent *) {
	layoutPanel();
}

void Panel::layoutPanel() {
	const auto w = qBound(1, width() - 24, 474);
	const auto h = qBound(1, height() - 24, 570);
	const auto margin = (w < 340) ? 12 : 20;
	const auto inner = qMax(1, w - 2 * margin);
	const auto sourceWidth = qMax(1, inner - (_close ? 42 : 0));
	const auto sourceHeight = _source->place(margin, 18, sourceWidth);
	if (_close) {
		_close->setText(QStringLiteral("×"));
		_close->setGeometry(w - margin - 30, 11, 30, 30);
	}
	const auto top = 18 + sourceHeight + 18;
	const auto rowHeight = qMax(36, fontMetrics().height() + 18);
	const auto place = [](QPushButton *b, int x, int y, int width, int height) {
		auto label = b->fontMetrics().elidedText(b->accessibleName(), Qt::ElideRight, width - 24);
		b->setText(label.replace(QStringLiteral("&"), QStringLiteral("&&")));
		b->setGeometry(x, y, width, height);
	};
	const auto bar = _scroll->verticalScrollBar()->sizeHint().width();
	const auto gutter = qMin(bar, margin);
	const auto bodyWidth = qMax(1, inner + gutter - bar);
	auto y = 0;
	if (_title) {
		y += _title->place(0, y, bodyWidth) + 9;
	}
	if (_message) {
		y += _message->place(0, y, bodyWidth) + 9;
	}
	for (const auto item : _items) {
		place(item, 0, y, bodyWidth, rowHeight);
		y += rowHeight + 5;
	}
	_body->resize(bodyWidth, y);
	const auto bottom = margin + (_actions.isEmpty() ? 0 : rowHeight + 7);
	const auto visible = qBound(0, y, qMax(0, h - top - bottom));
	_scroll->setGeometry(margin, top, inner + gutter, visible);
	const auto count = int(_actions.size());
	const auto cell = qMax(1, (inner + 8) / qMax(1, count) - 8);
	auto x = margin;
	for (const auto action : _actions) {
		place(action, x, top + visible + 7, cell, rowHeight);
		x += cell + 8;
	}
	const auto total = qMin(h, top + visible + bottom);
	_card->setGeometry((width() - w) / 2, (height() - total) / 2, w, total);
}

bool Panel::eventFilter(QObject *object, QEvent *event) {
	if (object == parentWidget()) {
		if (event->type() == QEvent::Resize) {
			setGeometry(parentWidget()->rect());
		} else if (event->type() == QEvent::PaletteChange) {
			applyTheme();
		}
	} else if (event->type() == QEvent::FocusIn) {
		if (const auto item = qobject_cast<QPushButton*>(object); _items.contains(item)) {
			_scroll->ensureWidgetVisible(item, 0, 4);
		}
	} else if (event->type() == QEvent::KeyPress) {
		const auto key = static_cast<QKeyEvent*>(event)->key();
		if (key == Qt::Key_Up || key == Qt::Key_Down) {
			return focusNextPrevChild(key == Qt::Key_Down);
		}
	}
	return false;
}

bool Panel::focusNextPrevChild(bool next) {
	const auto current = _focus.indexOf(qobject_cast<QPushButton*>(focusWidget()));
	const auto count = _focus.size();
	const auto index = current < 0
		? (next ? 0 : count - 1)
		: (current + (next ? 1 : -1) + count) % count;
	_focus[index]->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
	return true;
}

void Panel::keyPressEvent(QKeyEvent *event) {
	switch (event->key()) {
	case Qt::Key_Escape:
		if (_cancelable) {
			close();
		}
		break;
	case Qt::Key_Return:
	case Qt::Key_Enter:
		if (const auto key = qobject_cast<QPushButton*>(focusWidget()); _focus.contains(key)) {
			key->click();
		}
		break;
	case Qt::Key_Down:
	case Qt::Key_Up:
		focusNextPrevChild(event->key() == Qt::Key_Down);
		break;
	case Qt::Key_PageDown:
	case Qt::Key_PageUp:
		_scroll->verticalScrollBar()->triggerAction(event->key() == Qt::Key_PageDown
			? QAbstractSlider::SliderPageStepAdd : QAbstractSlider::SliderPageStepSub);
		break;
	}
}

void Panel::mousePressEvent(QMouseEvent *event) {
	if (_cancelable && event->button() == Qt::LeftButton && !_card->geometry().contains(event->pos())) {
		close();
	}
}

} // namespace

QWidget *Show(
		QWidget *parent,
		const QString &pluginId,
		const QJsonObject &options,
		std::function<void(int)> done) {
	if (!parent) {
		if (done) {
			done(kDismiss);
		}
		return nullptr;
	}
	const auto alert = new Panel(parent, pluginId, options, std::move(done));
	alert->show();
	alert->raise();
	alert->setFocus(Qt::OtherFocusReason);
	return alert;
}

} // namespace Plugins::Alert
