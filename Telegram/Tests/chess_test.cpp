#include "plugins/components/chess.h"

#include <QtCore/QJsonArray>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QScreen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <cassert>

using namespace Qt::Literals::StringLiterals;

namespace {

// A synthetic position after 1. e4 e5 2. Nf3 Nc6, bishop f1 selected.
QJsonObject Position() {
	return {
		{ u"board"_s, QJsonArray{
			-4, 0, -3, -5, -6, -3, -2, -4,
			-1, -1, -1, -1, 0, -1, -1, -1,
			0, 0, -2, 0, 0, 0, 0, 0,
			0, 0, 0, 0, -1, 0, 0, 0,
			0, 0, 0, 0, 1, 0, 0, 0,
			0, 0, 0, 0, 0, 2, 0, 0,
			1, 1, 1, 1, 0, 1, 1, 1,
			4, 2, 3, 5, 6, 3, 0, 4,
		} },
		{ u"palette"_s, QJsonArray{ QJsonArray{ 238, 238, 210 }, QJsonArray{ 118, 150, 86 } } },
		{ u"clocks"_s, QJsonArray{ u"4:52"_s, u"4:56"_s } },
		{ u"selected"_s, 61 },
		{ u"targets"_s, QJsonArray{ 52, 43, 34, 25, 16 } },
		{ u"last"_s, QJsonArray{ 1, 18 } },
		{ u"turn"_s, 1 },
		{ u"player"_s, 1 },
		{ u"level"_s, u"Средний"_s },
		{ u"status"_s, u"Ход белых"_s },
		{ u"tip"_s, u"Последний ход: b8–c6"_s },
		{ u"coords"_s, true },
		{ u"showHint"_s, true },
		{ u"canHint"_s, true },
		{ u"canUndo"_s, true },
		{ u"playing"_s, true },
		{ u"enabled"_s, true },
	};
}

template <typename Widget>
Widget *Visible(const QString &name) {
	for (const auto window : QApplication::topLevelWidgets()) {
		if (!window->isVisible()) continue;
		if (const auto result = window->findChild<Widget*>(name)) return result;
	}
	return nullptr;
}

QJsonObject Settings() {
	const auto field = [](QString key, QString label, QJsonArray items = {}) {
		return QJsonObject{
			{ u"key"_s, key }, { u"label"_s, label }, { u"items"_s, items },
		};
	};
	const auto fields = QJsonArray{
		field(u"mode"_s, u"Режим"_s, { u"Против бота"_s, u"Вдвоём за компьютером"_s }),
		field(u"color"_s, u"Ваш цвет"_s, { u"Белые"_s, u"Чёрные"_s }),
		field(u"level"_s, u"Сложность бота"_s, { u"Средний"_s, u"Сильный"_s }),
		field(u"clock"_s, u"Время на партию"_s, { u"Без часов"_s, u"5 минут"_s }),
		field(u"inc"_s, u"Прибавка за ход"_s, { u"Без прибавки"_s, u"+5 сек"_s }),
		field(u"auto_queen"_s, u"Всегда превращать в ферзя"_s),
		field(u"hint_btn"_s, u"Кнопка «Подсказка»"_s),
		field(u"board"_s, u"Доска"_s, { u"Классика"_s, u"Зелёная"_s }),
		field(u"hints"_s, u"Подсвечивать ходы фигуры"_s),
		field(u"show_last"_s, u"Подсвечивать последний ход"_s),
		field(u"show_coords"_s, u"Показывать координаты"_s),
		field(u"show_captured"_s, u"Показывать взятые фигуры"_s),
		field(u"auto_flip"_s, u"Поворачивать доску к игроку (вдвоём)"_s),
	};
	return { { u"fields"_s, fields } };
}

void Click(QWidget *board, int index, int target = -1) {
	const auto side = std::min(board->width(), board->height()) / 8;
	for (const auto type : { QEvent::MouseButtonPress, QEvent::MouseButtonRelease }) {
		if (type == QEvent::MouseButtonRelease && target >= 0) index = target;
		const auto point = QPointF(
			board->width() / 2 + (index % 8 - 3.5) * side,
			board->height() / 2 + (index / 8 - 3.5) * side);
		auto event = QMouseEvent(type, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(board, &event);
	}
}

} // namespace

int main(int argc, char **argv) {
	auto app = QApplication(argc, argv);
	auto frame = Position();
	auto calls = QStringList();
	auto data = QJsonObject();
	auto pgn = u"1. e4 e5 2. Nf3 Nc6 "_s.repeated(90) + u"*"_s;
	const auto invoke = [&](QString action, QJsonObject payload) {
		calls.push_back(action);
		data = payload;
		if (action == u"flip"_s) frame.insert(u"flipped"_s, true);
		if (action == u"settings"_s) return Settings();
		if (action == u"pgn"_s) return QJsonObject{ { u"text"_s, pgn } };
		return frame;
	};
	Plugins::Chess::Show(nullptr, invoke);
	app.processEvents();
	const auto board = Visible<QWidget>(u"chessBoard"_s);
	assert(board && Visible<QLabel>(u"chessStatus"_s)->text() == u"Ход белых"_s);
	assert(board->window()->height() <= board->screen()->availableGeometry().height());
	const auto screenshot = board->window()->grab();
	assert(!screenshot.isNull());
	if (argc == 2) {
		const auto saved = screenshot.save(QString::fromLocal8Bit(argv[1]));
		assert(saved);
	}
	Plugins::Chess::Show(nullptr, invoke);
	assert(Visible<QWidget>(u"chessBoard"_s) == board);
	for (const auto size : { QSize(340, 404), QSize(720, 460), QSize(500, 680) }) {
		board->window()->resize(size);
		app.processEvents();
		assert(board->window()->size() == size);
		for (const auto &name : { u"new"_s, u"undo"_s, u"hint"_s, u"flip"_s }) {
			const auto button = Visible<QPushButton>(name);
			assert(button && button->isVisible());
			assert(button->width() >= button->fontMetrics().horizontalAdvance(button->text()));
			assert(board->window()->rect().contains(button->geometry()));
			assert(!button->geometry().intersects(board->geometry()));
		}
		Click(board, 63);
		assert(data.value(u"square"_s).toInt() == 63);
	}
	const auto taps = calls.count(u"tap"_s);
	Click(board, 51, 35);
	assert(calls.count(u"tap"_s) == taps + 2 && data.value(u"square"_s).toInt() == 35);
	for (const auto key : { Qt::Key_Up, Qt::Key_Space }) {
		auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
		QApplication::sendEvent(board, &event);
	}
	assert(data.value(u"square"_s).toInt() == 44);
	Click(board, 36);
	assert(calls.back() == u"tap"_s && data.value(u"square"_s).toInt() == 36);
	Visible<QPushButton>(u"flip"_s)->click();
	Click(board, 36);
	assert(data.value(u"square"_s).toInt() == 27);
	Visible<QPushButton>(u"undo"_s)->click();
	assert(calls.back() == u"undo"_s);
	board->window()->findChild<QMenu*>()->actions().front()->trigger();
	app.processEvents();
	const auto history = board->window()->findChild<QPlainTextEdit*>();
	assert(history && history->isReadOnly() && history->toPlainText() == pgn);
	assert(history->verticalScrollBar()->maximum() > 0);
	const auto buttons = history->window()->findChild<QDialogButtonBox*>();
	const auto checkHistory = [&](QString next, QString status) {
		// A bot move or a timeout arrives while the history dialog is open.
		frame.insert(u"interval"_s, 1);
		Plugins::Chess::Show(nullptr, invoke);
		frame.remove(u"interval"_s);
		frame.insert(u"status"_s, status);
		pgn = next;
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		timeout.start(2000);
		const auto ticks = calls.count(u"tick"_s);
		while (calls.count(u"tick"_s) == ticks && timeout.isActive()) {
			app.processEvents(QEventLoop::WaitForMoreEvents);
		}
		assert(Visible<QLabel>(u"chessStatus"_s)->text() == status);
		assert(history->toPlainText() == next);
		for (const auto button : buttons->buttons()) {
			if (buttons->buttonRole(button) == QDialogButtonBox::ActionRole) button->click();
		}
		assert(app.clipboard()->text() == next);
	};
	checkHistory(u"1. e4 e5 *"_s, u"Ход белых"_s);
	checkHistory(u"1. e4 e5 0-1"_s, u"Время вышло. Победили чёрные"_s);
	history->window()->close();
	Visible<QPushButton>(u"new"_s)->click();
	app.processEvents();
	const auto combo = Visible<QComboBox>(u"mode"_s);
	assert(combo);
	const auto setup = combo->window();
	assert(setup->height() <= setup->screen()->availableGeometry().height());
	const auto scroll = setup->findChild<QScrollArea*>();
	assert(scroll && setup->rect().contains(setup->findChild<QDialogButtonBox*>()->geometry()));
	const auto flip = setup->findChild<QCheckBox*>(u"auto_flip"_s);
	const auto increment = setup->findChild<QComboBox*>(u"inc"_s);
	assert(!flip->isEnabled() && !increment->isEnabled());
	setup->findChild<QComboBox*>(u"level"_s)->setCurrentIndex(1);
	combo->setCurrentIndex(1);
	assert(flip->isEnabled() && !setup->findChild<QComboBox*>(u"level"_s)->isEnabled());
	setup->findChild<QComboBox*>(u"clock"_s)->setCurrentIndex(1);
	assert(increment->isEnabled());
	if (argc == 2) {
		const auto saved = setup->grab().save(QString::fromLocal8Bit(argv[1]) + u".settings.png"_s);
		assert(saved);
	}
	setup->resize(330, 270);
	app.processEvents();
	assert(scroll->verticalScrollBar()->maximum() > 0);
	scroll->ensureWidgetVisible(flip);
	assert(flip->isVisible() && scroll->viewport()->rect().contains(
		flip->mapTo(scroll->viewport(), flip->rect().center())));
	static_cast<QDialog*>(combo->window())->accept();
	assert(calls.back() == u"new"_s && data.value(u"mode"_s).toInt() == 1);
	assert(data.value(u"clock"_s).toInt() == 1 && data.size() == 2);
	board->window()->close();
	Plugins::Chess::Show(nullptr, invoke);
	assert(Visible<QWidget>(u"chessBoard"_s) != board);
	app.sendPostedEvents(nullptr, QEvent::DeferredDelete);
	assert(Visible<QWidget>(u"chessBoard"_s) && calls.count(u"close"_s) == 1);
	frame = { { u"kind"_s, u"info"_s }, { u"text"_s, u"Статистика"_s } };
	Plugins::Chess::Show(nullptr, invoke);
	frame = { { u"kind"_s, u"reset"_s } };
	Plugins::Chess::Show(nullptr, invoke);
	Plugins::Chess::Close();
	assert(calls.count(u"close"_s) == 2 && !calls.contains(u"reset"_s));
	const auto count = calls.size();
	app.sendPostedEvents(nullptr, QEvent::DeferredDelete);
	app.processEvents();
	assert(!Visible<QWidget>(u"chessBoard"_s) && calls.size() == count);
	for (const auto window : app.topLevelWidgets()) assert(!window->isVisible());
	frame = { { u"kind"_s, u"copy"_s }, { u"text"_s, u"1. e4 *"_s } };
	Plugins::Chess::Show(nullptr, invoke);
	assert(calls.back() == u"copied"_s && app.clipboard()->text() == u"1. e4 *"_s);
}
