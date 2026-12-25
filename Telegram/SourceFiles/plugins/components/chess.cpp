#include "plugins/components/chess.h"

#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QScreen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <array>
#include <utility>

namespace Plugins::Chess {
namespace {

using namespace Qt::Literals::StringLiterals;

QSize FitDialog(QWidget *dialog, QSize wanted) {
	if (const auto screen = dialog->screen()) {
		return wanted.boundedTo(screen->availableGeometry().size() - QSize(20, 48));
	}
	return wanted;
}

class Board final : public QWidget {
public:
	explicit Board(QWidget *parent, std::function<void(int)> tap)
	: QWidget(parent)
	, _tap(std::move(tap)) {
		setObjectName(u"chessBoard"_s);
		setAccessibleName(u"Шахматная доска"_s);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMinimumSize(144, 144);
		setFocusPolicy(Qt::StrongFocus);
	}

	void display(const QJsonObject &frame) {
		_pressed = -1;
		_frame = frame;
		_flipped = frame.value(u"flipped"_s).toBool();
		_enabled = frame.value(u"enabled"_s).toBool()
			&& !frame.value(u"promotion"_s).toBool();
		setCursor(_enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
		update();
	}

private:
	[[nodiscard]] int side() const {
		return std::min(width(), height()) / 8;
	}

	[[nodiscard]] QPoint origin() const {
		return QPoint(width() / 2, height() / 2) - QPoint(side(), side()) * 4;
	}

	[[nodiscard]] int square(int index) const {
		return _flipped ? 63 - index : index;
	}

	[[nodiscard]] int cell(QPoint point) const {
		const auto p = point - origin();
		const auto size = side();
		return QRect(0, 0, size * 8, size * 8).contains(p)
			? (p.y() / size) * 8 + p.x() / size
			: -1;
	}

	void mousePressEvent(QMouseEvent *event) override {
		_pressed = (_enabled && event->button() == Qt::LeftButton)
			? cell(event->pos()) : -1;
		_cursor = -1;
		update();
	}

	void mouseReleaseEvent(QMouseEvent *event) override {
		const auto from = std::exchange(_pressed, -1);
		const auto to = cell(event->pos());
		if (!_enabled || from < 0 || to < 0 || event->button() != Qt::LeftButton) {
			return;
		}
		if (from != to && square(from) != _frame.value(u"selected"_s).toInt(-1)) {
			const auto source = _frame.value(u"board"_s).toArray().at(square(from)).toInt();
			if (source * _frame.value(u"turn"_s).toInt() <= 0) return;
			_tap(square(from));
		}
		_tap(square(to));
	}

	void keyPressEvent(QKeyEvent *event) override {
		auto index = (_cursor < 0) ? 52 : _cursor;
		switch (event->key()) {
		case Qt::Key_Up: index = std::max(index - 8, index % 8); break;
		case Qt::Key_Down: index = std::min(index + 8, 56 + index % 8); break;
		case Qt::Key_Left: index -= (index % 8 != 0); break;
		case Qt::Key_Right: index += (index % 8 != 7); break;
		case Qt::Key_Space:
		case Qt::Key_Return:
			if (_enabled) _tap(square(index));
			break;
		default: QWidget::keyPressEvent(event); return;
		}
		_cursor = index;
		update();
	}

	void paintEvent(QPaintEvent *) override {
		const auto board = _frame.value(u"board"_s).toArray();
		if (board.size() != 64) return;
		const auto colors = _frame.value(u"palette"_s).toArray();
		const auto background = [&](int i) {
			const auto rgb = colors.at(i).toArray();
			return QColor(rgb.at(0).toInt(), rgb.at(1).toInt(), rgb.at(2).toInt());
		};
		const auto light = background(0), dark = background(1);
		const auto targets = _frame.value(u"targets"_s).toArray();
		const auto last = _frame.value(u"last"_s).toArray();
		const auto hint = _frame.value(u"hint"_s).toArray();
		const auto size = side();
		auto painter = QPainter(this);
		painter.translate(origin());
		painter.setRenderHint(QPainter::Antialiasing);
		auto label = font();
		label.setPixelSize(std::clamp(size / 5, 6, 14));
		label.setBold(true);
		painter.setFont(label);

		// Draw the filled text glyphs as paths so both sides have an outline
		// on light squares, regardless of the application's theme.
		auto symbols = font();
		symbols.setPixelSize(size * 7 / 8);
		auto glyphs = std::array<QPainterPath, 7>();
		for (auto i = 1; i <= 6; ++i) {
			glyphs[i].addText(0, 0, symbols, QString(QChar(0x2660 - i)) + QChar(0xFE0E));
		}
		for (auto i = 0; i != 64; ++i) {
			const auto sq = square(i);
			const auto piece = board.at(sq).toInt();
			const auto x = i % 8, y = i / 8;
			const auto r = QRect(x * size, y * size, size, size);
			const auto center = QRectF(r).center();
			painter.fillRect(r, ((x + y) % 2) ? dark : light);
			if (last.contains(sq)) painter.fillRect(r, QColor(248, 218, 62, 120));
			if (hint.contains(sq)) painter.fillRect(r, QColor(47, 195, 112, 156));
			if (sq == _frame.value(u"check"_s).toInt(-1)) {
				painter.fillRect(r, QColor(227, 55, 45, 172));
			}
			if (sq == _frame.value(u"selected"_s).toInt(-1)) {
				painter.fillRect(r, QColor(32, 132, 210, 146));
			}
			if (targets.contains(sq)) {
				painter.setPen(Qt::NoPen);
				painter.setBrush(QColor(22, 44, 52, 108));
				if (piece) {
					painter.setBrush(Qt::NoBrush);
					painter.setPen(QPen(QColor(166, 40, 21, 190), size * .07));
				}
				const auto radius = size * (piece ? .45 : .14);
				painter.drawEllipse(center, radius, radius);
			}
			if (piece && piece >= -6 && piece <= 6) {
				const auto &glyph = glyphs[std::abs(piece)];
				const auto ink = QColor(31, 33, 37), paper = QColor(255, 254, 248);
				painter.setBrush((piece > 0) ? paper : ink);
				painter.setPen(QPen((piece > 0) ? ink : paper, size * .018));
				painter.drawPath(glyph.translated(center - glyph.boundingRect().center()));
			}
			if (_frame.value(u"coords"_s).toBool()) {
				painter.setPen(QColor(26, 29, 34, 195));
				const auto inner = r.adjusted(2, 0, -2, -1);
				if (!x) painter.drawText(inner, Qt::AlignTop | Qt::AlignLeft,
					QString::number(8 - sq / 8));
				if (y == 7) painter.drawText(inner, Qt::AlignBottom | Qt::AlignRight,
					QString(QChar('a' + sq % 8)));
			}
			if (hasFocus() && _cursor == i) {
				painter.setBrush(Qt::NoBrush);
				painter.setPen(QPen(palette().highlight().color(), 2));
				painter.drawRect(r.adjusted(1, 1, -1, -1));
			}
		}
	}

	const std::function<void(int)> _tap;
	QJsonObject _frame;
	int _pressed = -1;
	int _cursor = -1;
	bool _enabled = false;
	bool _flipped = false;
};

QMessageBox *Message(QWidget *parent, QString title, QString text, bool confirm = false) {
	const auto dialog = new QMessageBox(parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setTextFormat(Qt::PlainText);
	dialog->setWindowTitle(title);
	dialog->setText(text);
	dialog->setTextInteractionFlags(Qt::TextSelectableByMouse);
	if (confirm) {
		dialog->setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
		dialog->setDefaultButton(QMessageBox::Cancel);
	}
	return dialog;
}

void Copy(const Invoke &invoke, const QJsonObject &value) {
	if (const auto text = value.value(u"text"_s).toString(); !text.isEmpty()) {
		QApplication::clipboard()->setText(text);
		invoke(u"copied"_s, value);
	}
}

class Window final : public QDialog {
public:
	explicit Window(QWidget *parent, Invoke invoke)
	: QDialog(parent)
	, _invoke(std::move(invoke)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(u"Шахматы"_s);
		resize(FitDialog(this, QSize(514, 696)));
		const auto layout = new QVBoxLayout(this);
		layout->setContentsMargins(16, 14, 16, 14);
		layout->setSpacing(8);
		const auto header = new QHBoxLayout();
		const auto title = new QVBoxLayout();
		title->setSpacing(2);
		_status = new QLabel(this);
		_status->setObjectName(u"chessStatus"_s);
		auto large = font();
		large.setPixelSize(19);
		large.setBold(true);
		_status->setFont(large);
		_status->setWordWrap(true);
		title->addWidget(_status);
		_tip = new QLabel(this);
		_tip->setWordWrap(true);
		_tip->setForegroundRole(QPalette::WindowText);
		title->addWidget(_tip);
		header->addLayout(title, 1);
		const auto menuButton = new QToolButton(this);
		menuButton->setText(u"Меню"_s);
		menuButton->setMinimumWidth(menuButton->sizeHint().width() + 16);
		menuButton->setPopupMode(QToolButton::InstantPopup);
		const auto menu = new QMenu(menuButton);
		menuButton->setMenu(menu);
		header->addWidget(menuButton);
		layout->addLayout(header);
		menu->addAction(u"История ходов"_s, this, &Window::history);
		menu->addAction(u"Скопировать партию (PGN)"_s, this, &Window::copyPgn);
		menu->addAction(u"Скопировать позицию (FEN)"_s, this, [=, this] {
			if (_invoke) Copy(_invoke, _invoke(u"fen"_s, {}));
		});
		menu->addSeparator();
		menu->addAction(u"Статистика"_s, this, [=, this] { info(u"stats"_s); });
		menu->addAction(u"Команды"_s, this, [=, this] { info(u"help"_s); });
		menu->addSeparator();
		_resign = menu->addAction(u"Сдаться…"_s, this, [=, this] {
			const auto dialog = Message(this, u"Сдаться?"_s,
				u"Партия будет засчитана как поражение."_s, true);
			connect(dialog, &QDialog::finished, this, [=, this](int result) {
				if (result == QMessageBox::Yes) dispatch(u"resign"_s);
			});
			dialog->open();
		});

		const auto strip = [&](int index) {
			const auto row = new QHBoxLayout();
			_side[index] = new QLabel(this);
			_taken[index] = new QLabel(this);
			_taken[index]->setMinimumWidth(0);
			_taken[index]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
			_time[index] = new QLabel(this);
			_time[index]->setFont(large);
			row->addWidget(_side[index]);
			row->addWidget(_taken[index], 1);
			row->addWidget(_time[index]);
			layout->addLayout(row);
		};
		strip(0);
		_board = new Board(this, [=, this](int square) {
			dispatch(u"tap"_s, { { u"square"_s, square } });
		});
		layout->addWidget(_board, 1);
		strip(1);

		_promotion = new QWidget(this);
		const auto choices = new QHBoxLayout(_promotion);
		choices->setContentsMargins(0, 0, 0, 0);
		auto piece = 5;
		for (const auto &text : { u"Ферзь"_s, u"Ладья"_s, u"Слон"_s, u"Конь"_s }) {
			const auto choice = new QPushButton(text, _promotion);
			choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			connect(choice, &QPushButton::clicked, this, [=, this] {
				dispatch(u"promote"_s, { { u"piece"_s, piece } });
			});
			choices->addWidget(choice);
			--piece;
		}
		layout->addWidget(_promotion);
		_controls = new QGridLayout();
		layout->addLayout(_controls);
		const auto button = [&](QString text, QString action) {
			const auto result = new QPushButton(text, this);
			result->setObjectName(action);
			result->setAutoDefault(false);
			connect(result, &QPushButton::clicked, this, [=, this] {
				if (action == u"new"_s) setupGame();
				else dispatch(action);
			});
			result->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			return result;
		};
		_newGame = button(u"Новая игра…"_s, u"new"_s);
		_undo = button(u"Отменить ход"_s, u"undo"_s);
		_hint = button(u"Подсказка"_s, u"hint"_s);
		_flip = button(u"Повернуть"_s, u"flip"_s);
		updateLayout();
		_timer.setSingleShot(true);
		connect(&_timer, &QTimer::timeout, this, [=, this] { dispatch(u"tick"_s); });
		connect(this, &QDialog::finished, this, [=, this] { stop(); });
	}

	~Window() override {
		stop();
	}

	void stop() {
		_timer.stop();
		if (auto invoke = std::exchange(_invoke, {})) {
			invoke(u"close"_s, {});
		}
	}

	void render(const QJsonObject &frame) {
		if (frame.isEmpty()) {
			close();
			return;
		}
		if (const auto interval = frame.value(u"interval"_s).toInt(); interval > 0) {
			_timer.start(interval);
		} else {
			_timer.stop();
		}
		const auto full = frame.contains(u"board"_s);
		const auto clocks = frame.value(u"clocks"_s).toArray();
		if (full) {
			_flipped = frame.value(u"flipped"_s).toBool();
			_status->setText(frame.value(u"status"_s).toString());
			_tip->setText(frame.value(u"tip"_s).toString());
			_board->display(frame);
			_undo->setEnabled(frame.value(u"canUndo"_s).toBool());
			_hint->setVisible(frame.value(u"showHint"_s).toBool());
			_hint->setEnabled(frame.value(u"canHint"_s).toBool());
			_promotion->setVisible(frame.value(u"promotion"_s).toBool());
			_resign->setEnabled(frame.value(u"playing"_s).toBool());
			refreshHistory();
			updateLayout();
		}
		for (auto i = 0; i != 2; ++i) {
			const auto index = _flipped ? i : 1 - i;
			_time[i]->setText(clocks.at(index).toString());
			_time[i]->setVisible(!clocks.isEmpty());
			if (!full) continue;
			const auto side = index ? -1 : 1;
			auto label = index ? u"Чёрные"_s : u"Белые"_s;
			if (!frame.value(u"local"_s).toBool()) {
				label += (side == frame.value(u"player"_s).toInt())
					? u" · Вы"_s : u" · Бот · "_s + frame.value(u"level"_s).toString();
			}
			_side[i]->setText(label);
			_taken[i]->setText(frame.value(u"captured"_s).toArray().at(index).toString());
			const auto active = (frame.value(u"turn"_s).toInt() == side);
			auto scheme = palette();
			if (active) {
				const auto dark = scheme.window().color().lightness() < 128;
				scheme.setColor(QPalette::WindowText,
					dark ? QColor(111, 200, 255) : QColor(0, 99, 160));
			}
			_time[i]->setPalette(scheme);
		}
	}

private:
	void resizeEvent(QResizeEvent *event) override {
		QDialog::resizeEvent(event);
		updateLayout();
	}

	void updateLayout() {
		const auto compact = height() < 500 || width() < 420;
		const auto margin = compact ? 8 : 16;
		layout()->setContentsMargins(margin, margin - 2, margin, margin - 2);
		layout()->setSpacing(compact ? 4 : 8);
		const auto buttons = std::array{ _newGame, _undo, _hint, _flip };
		auto needed = 0;
		auto count = 0;
		for (const auto button : buttons) {
			if (button->isHidden()) continue;
			needed = std::max(needed, button->sizeHint().width());
			++count;
		}
		const auto columns = (needed * count + (count - 1) * _controls->horizontalSpacing()
				<= width() - 2 * margin) ? count : 2;
		if (columns == _columns && count == _count) return;
		_columns = columns;
		_count = count;
		auto index = 0;
		for (const auto button : buttons) {
			_controls->removeWidget(button);
			if (button->isHidden()) continue;
			const auto span = (count == 3 && columns == 2 && index == 2) ? 2 : 1;
			_controls->addWidget(button, index / columns, index % columns, 1, span);
			++index;
		}
	}

	void dispatch(QString action, QJsonObject payload = {}) {
		if (_invoke) render(_invoke(action, payload));
	}

	void copyPgn() {
		if (_invoke) Copy(_invoke, _invoke(u"pgn"_s, {}));
	}

	void refreshHistory() {
		if (!_history || !_history->isVisible() || !_invoke) return;
		const auto text = _invoke(u"pgn"_s, {}).value(u"text"_s).toString();
		_historyCopy->setEnabled(!text.isEmpty() && text != u"*"_s);
		const auto shown = (text == u"*"_s) ? u"Ходов пока нет"_s : text;
		if (_history->toPlainText() == shown) return;
		_history->setPlainText(shown);
		_history->moveCursor(QTextCursor::End);
	}

	void history() {
		if (!_invoke) return;
		const auto dialog = new QDialog(this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(u"История ходов"_s);
		const auto layout = new QVBoxLayout(dialog);
		_history = new QPlainTextEdit(dialog);
		_history->setReadOnly(true);
		layout->addWidget(_history);
		const auto buttons = new QDialogButtonBox(dialog);
		_historyCopy = buttons->addButton(u"Скопировать PGN"_s, QDialogButtonBox::ActionRole);
		buttons->addButton(u"Закрыть"_s, QDialogButtonBox::RejectRole);
		connect(_historyCopy, &QPushButton::clicked, this, &Window::copyPgn);
		connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
		layout->addWidget(buttons);
		dialog->resize(FitDialog(dialog, QSize(440, 280)));
		dialog->open();
		refreshHistory();
	}

	void info(QString action) {
		if (!_invoke) return;
		const auto data = _invoke(action, {});
		Message(this, data.value(u"title"_s).toString(), data.value(u"text"_s).toString())->open();
	}

	void setupGame() {
		if (!_invoke) return;
		const auto config = _invoke(u"settings"_s, {});
		const auto dialog = new QDialog(this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(u"Новая игра"_s);
		const auto outer = new QVBoxLayout(dialog);
		const auto scroll = new QScrollArea(dialog);
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setWidgetResizable(true);
		const auto form = new QWidget(scroll);
		const auto layout = new QFormLayout(form);
		layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
		layout->setContentsMargins(2, 2, 2, 2);
		scroll->setWidget(form);
		outer->addWidget(scroll);
		auto original = QJsonObject();
		for (const auto &entry : config.value(u"fields"_s).toArray()) {
			const auto field = entry.toObject();
			const auto items = field.value(u"items"_s).toArray();
			const auto key = field.value(u"key"_s).toString();
			const auto label = field.value(u"label"_s).toString();
			const auto value = field.value(u"value"_s);
			original.insert(key, value);
			if (items.isEmpty()) {
				const auto check = new QCheckBox(label, form);
				check->setObjectName(key);
				check->setChecked(value.toBool());
				layout->addRow(check);
			} else {
				const auto combo = new QComboBox(form);
				combo->setObjectName(key);
				for (const auto &item : items) combo->addItem(item.toString());
				combo->setCurrentIndex(value.toInt());
				layout->addRow(label, combo);
			}
		}
		const auto dependent = [&](QString key, QString target, bool whenSet) {
			const auto source = form->findChild<QComboBox*>(key);
			const auto field = form->findChild<QWidget*>(target);
			if (!source || !field) return;
			const auto update = [=] {
				const auto enabled = (source->currentIndex() > 0) == whenSet;
				field->setEnabled(enabled);
				if (const auto label = layout->labelForField(field)) label->setEnabled(enabled);
			};
			connect(source, &QComboBox::currentIndexChanged, field, update);
			update();
		};
		dependent(u"mode"_s, u"level"_s, false);
		dependent(u"mode"_s, u"color"_s, false);
		dependent(u"mode"_s, u"auto_flip"_s, true);
		dependent(u"clock"_s, u"inc"_s, true);
		if (_resign->isEnabled()) {
			const auto warning = new QLabel(u"Новая игра заменит текущую партию."_s, dialog);
			warning->setWordWrap(true);
			outer->addWidget(warning);
		}
		const auto buttons = new QDialogButtonBox(dialog);
		buttons->addButton(u"Начать"_s, QDialogButtonBox::AcceptRole);
		buttons->addButton(u"Отмена"_s, QDialogButtonBox::RejectRole);
		outer->addWidget(buttons);
		dialog->resize(FitDialog(dialog, form->sizeHint() + QSize(54, 100)));
		connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
		connect(dialog, &QDialog::accepted, this, [=, this] {
			auto changes = QJsonObject();
			for (const auto combo : dialog->findChildren<QComboBox*>()) {
				const auto key = combo->objectName();
				if (combo->isEnabled() && original.value(key).toInt() != combo->currentIndex()) {
					changes.insert(key, combo->currentIndex());
				}
			}
			for (const auto check : dialog->findChildren<QCheckBox*>()) {
				const auto key = check->objectName();
				if (check->isEnabled() && original.value(key).toBool() != check->isChecked()) {
					changes.insert(key, check->isChecked());
				}
			}
			dispatch(u"new"_s, changes);
		});
		dialog->open();
	}

	Invoke _invoke;
	QTimer _timer;
	Board *_board = nullptr;
	QLabel *_status = nullptr;
	QLabel *_tip = nullptr;
	QLabel *_side[2] = {};
	QLabel *_taken[2] = {};
	QLabel *_time[2] = {};
	QWidget *_promotion = nullptr;
	QGridLayout *_controls = nullptr;
	QPushButton *_newGame = nullptr;
	QPushButton *_undo = nullptr;
	QPushButton *_hint = nullptr;
	QPushButton *_flip = nullptr;
	QPointer<QPlainTextEdit> _history;
	QPointer<QPushButton> _historyCopy;
	QAction *_resign = nullptr;
	int _columns = 0;
	int _count = 0;
	bool _flipped = false;
};

QPointer<Window> window;
QPointer<QMessageBox> reset;
QPointer<QMessageBox> notice;

} // namespace

void Show(QWidget *parent, Invoke invoke) {
	const auto result = invoke(u"open"_s, {});
	const auto kind = result.value(u"kind"_s).toString();
	if (kind == u"copy"_s) {
		Copy(invoke, result);
	} else if (kind == u"info"_s) {
		if (notice) notice->reject();
		notice = Message(parent, result.value(u"title"_s).toString(),
			result.value(u"text"_s).toString());
		notice->open();
	} else if (kind == u"reset"_s) {
		if (reset) {
			reset->raise();
			return;
		}
		reset = Message(parent, u"Сбросить статистику?"_s,
			u"Счётчики побед, ничьих и поражений будут обнулены."_s, true);
		QObject::connect(reset, &QDialog::finished, reset, [=](int code) {
			reset.clear();
			if (code == QMessageBox::Yes) invoke(u"reset"_s, {});
		});
		reset->open();
	} else if (result.value(u"board"_s).toArray().size() == 64) {
		if (!window) {
			window = new Window(parent, std::move(invoke));
			QObject::connect(window, &QDialog::finished, window, [] { window.clear(); });
		}
		window->render(result);
		window->show();
		window->raise();
		window->activateWindow();
	}
}

void Close() {
	if (notice) notice->reject();
	if (reset) reset->reject();
	if (window) {
		window->stop();
		window->close();
	}
}

} // namespace Plugins::Chess
