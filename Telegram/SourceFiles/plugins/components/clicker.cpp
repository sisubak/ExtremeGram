#include "plugins/components/clicker.h"

#include <QtCore/QBuffer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QScreen>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QButtonGroup>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <array>
#include <utility>

namespace Plugins::Clicker {
namespace {

constexpr auto kStyle = R"(
QDialog, QScrollArea, QScrollArea > QWidget > QWidget { background: #13111e; }
QMenu { color: #f5efff; background: #2a233f; border: 1px solid #433857; }
QMenu::item { padding: 9px 20px; }
QMenu::item:selected { background: #493472; }
QMenu::item:disabled { color: #9e96b0; }
QLabel, QPushButton { color: #f5efff; font-size: 14px; }
QLabel#score { font-size: 38px; font-weight: bold; }
QLabel#hint { color: #b6accb; font-size: 13px; }
QLabel#notice { color: #ff9cc9; font-size: 13px; font-weight: bold; }
QPushButton { border: 1px solid #433857; border-radius: 12px; padding: 10px 8px;
              background: #2a233f; font-weight: bold; }
QPushButton:hover { background: #413059; }
QPushButton:focus { border-color: #b49bff; }
QPushButton:pressed { background: #523861; }
QPushButton:disabled { color: #9e96b0; background: #221e30; border-color: #342f43; }
QPushButton#tab { border-color: transparent; background: #211e30; color: #c0b7d2; }
QPushButton#tab:hover { background: #302943; }
QPushButton#tab:checked { background: #493472; color: white; }
QPushButton#tab:focus { border-color: #aa8ced; }
QPushButton#buy:enabled { color: #ffabd2; border-color: #94476e; }
QProgressBar { border: none; border-radius: 4px; background: #342c43; }
QProgressBar::chunk { border-radius: 4px; background: qlineargradient(x1:0,y1:0,x2:1,y2:0,
                     stop:0 #a982ff,stop:0.55 #ff67ac,stop:1 #ffae73); }
QScrollBar:vertical { width: 7px; background: transparent; }
QScrollBar::handle:vertical { background: #57496e; min-height: 24px; border-radius: 3px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
)";

constexpr auto kPhotoSize = 256;
constexpr auto kMaxEncoded = 384 * 1024;

QString EncodePhoto(const QString &path) {
	const auto file = QFileInfo(path);
	if (!file.isFile() || file.size() > 8 * 1024 * 1024) return {};
	auto reader = QImageReader(path);
	const auto format = reader.format();
	if (format != "png" && format != "jpeg") return {};
	const auto size = reader.size();
	if (size.isEmpty() || size.width() > 4096 || size.height() > 4096) return {};
	reader.setAutoTransform(true);
	const auto side = std::min(size.width(), size.height());
	reader.setClipRect(QRect((size.width() - side) / 2, (size.height() - side) / 2, side, side));
	if (side > kPhotoSize) reader.setScaledSize(QSize(kPhotoSize, kPhotoSize));
	const auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
	if (image.isNull() || image.width() != image.height() || image.width() > kPhotoSize) return {};
	// Give the plugin only the cropped pixels, never a file name or EXIF.
	const auto pixels = QImage(image.constBits(), image.width(), image.height(),
		image.bytesPerLine(), image.format());
	auto output = QBuffer();
	if (!output.open(QIODevice::WriteOnly) || !pixels.save(&output, "PNG")) return {};
	const auto encoded = output.data().toBase64();
	return encoded.size() <= kMaxEncoded ? QString::fromLatin1(encoded) : QString();
}

QImage DecodePhoto(const QString &encoded) {
	if (encoded.isEmpty() || encoded.size() > kMaxEncoded) return {};
	auto bytes = QByteArray::fromBase64(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
	auto buffer = QBuffer(&bytes);
	if (bytes.isEmpty() || !buffer.open(QIODevice::ReadOnly)) return {};
	auto reader = QImageReader(&buffer, "png");
	reader.setAutoDetectImageFormat(false);
	const auto size = reader.size();
	if (size.isEmpty() || size.width() != size.height() || size.width() > kPhotoSize) return {};
	return reader.read();
}

QLabel *Label(QWidget *parent, const QString &role = {}) {
	const auto result = new QLabel(parent);
	result->setTextFormat(Qt::PlainText);
	result->setAlignment(Qt::AlignCenter);
	result->setObjectName(role);
	return result;
}

QPushButton *Button(QWidget *parent, const QString &text = {}) {
	const auto result = new QPushButton(text, parent);
	result->setAutoDefault(false);
	result->setCursor(Qt::PointingHandCursor);
	return result;
}

// Keep animation independent of the game's one-second tick. At most six
// transient labels are drawn, even with a very fast keyboard or mouse.
class Target final : public QAbstractButton {
public:
	explicit Target(QWidget *parent) : QAbstractButton(parent) {
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::StrongFocus);
		setAccessibleName(QStringLiteral("Набрать очки"));
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMinimumHeight(154);
		_time.start();
		connect(&_frames, &QTimer::timeout, this, [this] {
			if (_time.elapsed() - _gains[_last].start >= kDuration) _frames.stop();
			update();
		});
	}

	void setPhoto(QImage photo) {
		_photo = std::move(photo);
		update();
	}

	void render(const QString &emoji, const QString &gain) {
		if (!gain.isEmpty()) {
			_last = (_last + 1) % _gains.size();
			_gains[_last] = { gain, _time.elapsed() };
			if (!_frames.isActive()) _frames.start(16);
		}
		if (emoji != _emoji || !gain.isEmpty()) {
			_emoji = emoji;
			update();
		}
	}

private:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.translate(width() / 2., height() / 2.);
		const auto radius = std::min({ width() * .34, height() * .416, 148. });
		p.scale(radius / 100., radius / 100.);
		p.setPen(Qt::NoPen);
		auto halo = QRadialGradient(0, 0, 120);
		halo.setColorAt(.54, QColor(250, 64, 151, 85));
		halo.setColorAt(1., QColor(250, 64, 151, 0));
		p.setBrush(halo);
		p.drawEllipse(QPointF(), 120, 120);
		const auto now = _time.elapsed();
		const auto age = now - _gains[_last].start;
		p.save();
		const auto scale = isDown() ? .92 : 1. + .04 * std::max(0., 1. - age / 155.);
		p.scale(scale, scale);
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(QColor(hasFocus() ? 0xffc6de : 0x884371), 1.5));
		p.drawEllipse(QPointF(), 100, 100);
		auto fill = QLinearGradient(0, -92, 0, 92);
		fill.setColorAt(0., QColor(0x844477));
		fill.setColorAt(.62, QColor(0x502a54));
		fill.setColorAt(1., QColor(0x352044));
		p.setPen(QPen(QColor(underMouse() ? 0xffcce4 : 0xff78bc), 2.5));
		p.setBrush(fill);
		p.drawEllipse(QPointF(), 92, 92);
		auto f = font();
		if (_photo.isNull()) {
			f.setPixelSize(83);
			p.setFont(f);
			p.drawText(QRect(-88, -78, 176, 128), Qt::AlignCenter, _emoji);
			f.setPixelSize(15);
			f.setBold(true);
			p.setFont(f);
			p.setPen(Qt::white);
			p.drawText(QRect(-84, 37, 168, 35), Qt::AlignCenter, QStringLiteral("Нажимай"));
		} else {
			auto circle = QPainterPath();
			circle.addEllipse(QPointF(), 90, 90);
			p.setClipPath(circle);
			p.setRenderHint(QPainter::SmoothPixmapTransform);
			p.drawImage(QRect(-90, -90, 180, 180), _photo);
		}
		p.restore();
		f.setPixelSize(20);
		f.setBold(true);
		p.setFont(f);
		p.setPen(QColor(0xffcfe6));
		for (auto i = 0; i != int(_gains.size()); ++i) {
			const auto &gain = _gains[i];
			const auto t = (now - gain.start) / double(kDuration);
			if (t >= 1.) continue;
			p.setOpacity(1. - t * t);
			const auto x = (i % 2 ? 1 : -1) * 79;
			p.drawText(QRectF(x - 58, 12 - (i / 2) * 32 - t * 65, 116, 30), Qt::AlignCenter, gain.text);
		}
	}

	static constexpr auto kDuration = 520;
	struct Gain {
		QString text;
		qint64 start = -kDuration;
	};
	QString _emoji;
	QImage _photo;
	QElapsedTimer _time;
	QTimer _frames;
	std::array<Gain, 6> _gains;
	int _last = 0;
};

QWidget *Tabs(QWidget *parent, std::initializer_list<std::pair<QString, QWidget*>> pages) {
	const auto container = new QWidget(parent);
	const auto layout = new QVBoxLayout(container);
	layout->setContentsMargins(0, 0, 0, 0);
	const auto bar = new QHBoxLayout();
	layout->addLayout(bar);
	const auto stack = new QStackedWidget(container);
	const auto group = new QButtonGroup(container);
	layout->addWidget(stack, 1);
	for (const auto &[name, page] : pages) {
		const auto tab = Button(container, name);
		tab->setObjectName(QStringLiteral("tab"));
		tab->setCheckable(true);
		group->addButton(tab);
		bar->addWidget(tab, 1);
		const auto index = stack->addWidget(page);
		tab->setChecked(!index);
		QObject::connect(tab, &QPushButton::clicked, stack, [=] { stack->setCurrentIndex(index); });
	}
	return container;
}

// Update existing controls in place so a tick cannot interrupt a purchase,
// change keyboard focus or move the list back to its beginning.
class List final : public QScrollArea {
public:
	explicit List(QWidget *parent, std::function<void(QString)> buy = {})
	: QScrollArea(parent)
	, _buy(std::move(buy)) {
		setFrameShape(QFrame::NoFrame);
		setWidgetResizable(true);
		setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		setWidget(new QWidget(this));
		_rows = new QVBoxLayout(widget());
		_rows->setContentsMargins(4, 0, 8, 0);
		_rows->setSpacing(12);
		_rows->setAlignment(Qt::AlignTop);
	}

	void render(const QJsonArray &items) {
		if (_items == items) return;
		_items = items;
		while (_controls.size() < items.size()) {
			const auto label = Label(widget());
			label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
			label->setWordWrap(true);
			label->setMargin(5);
			const auto line = new QHBoxLayout();
			line->addWidget(label, 1);
			const auto button = _buy ? Button(widget()) : nullptr;
			if (button) {
				button->setObjectName(QStringLiteral("buy"));
				button->setMinimumWidth(98);
				line->addWidget(button);
				connect(button, &QPushButton::clicked, this, [this, button] {
					_buy(button->property("itemId").toString());
				});
			}
			_rows->addLayout(line);
			_controls.push_back({ label, button });
		}
		for (auto i = 0; i < _controls.size(); ++i) {
			const auto [label, button] = _controls[i];
			label->setVisible(i < items.size());
			if (button) button->setVisible(i < items.size());
			if (i >= items.size()) continue;
			if (!button) {
				label->setText(items[i].toString());
				continue;
			}
			const auto item = items[i].toObject();
			const auto name = item.value(QStringLiteral("name")).toString();
			label->setText(name + QChar(u'\n') + item.value(QStringLiteral("detail")).toString());
			button->setProperty("itemId", item.value(QStringLiteral("id")).toString());
			button->setText(item.value(QStringLiteral("cost")).toString());
			button->setAccessibleName(QStringLiteral("Купить %1 за %2").arg(name, button->text()));
			button->setEnabled(item.value(QStringLiteral("enabled")).toBool());
		}
	}

private:
	QVBoxLayout *_rows = nullptr;
	QVector<std::pair<QLabel*, QPushButton*>> _controls;
	QJsonArray _items;
	std::function<void(QString)> _buy;
};

class Window final : public QDialog {
public:
	Window(QWidget *parent, Invoke invoke)
	: QDialog(parent)
	, _invoke(std::move(invoke)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(QStringLiteral("Альтушка Кликер"));
		setStyleSheet(QString::fromLatin1(kStyle));
		auto size = QSize(470, 656);
		if (const auto display = screen()) {
			size = size.boundedTo(display->availableGeometry().size() - QSize(20, 48));
		}
		resize(size);
		const auto layout = new QVBoxLayout(this);
		layout->setContentsMargins(16, 12, 16, 16);
		layout->setSpacing(8);
		_score = Label(this, QStringLiteral("score"));
		_income = Label(this);
		_status = Label(this, QStringLiteral("notice"));
		_status->setWordWrap(true);
		layout->addWidget(_score);
		layout->addWidget(_income);
		layout->addWidget(_status);
		const auto game = new QWidget(this);
		const auto body = new QVBoxLayout(game);
		body->setContentsMargins(0, 4, 0, 0);
		_target = new Target(game);
		_target->setObjectName(QStringLiteral("clickerTarget"));
		body->addWidget(_target, 1);
		connect(_target, &QAbstractButton::clicked, this, [this] { send(QStringLiteral("click")); });
		_combo = Label(game);
		body->addWidget(_combo);
		_fever = new QProgressBar(game);
		_fever->setTextVisible(false);
		_fever->setRange(0, 1000);
		_fever->setFixedHeight(8);
		body->addWidget(_fever);
		_bonus = Label(game, QStringLiteral("hint"));
		_bonus->setWordWrap(true);
		body->addWidget(_bonus);
		const auto actions = new QHBoxLayout();
		_lucky = Button(game);
		_prestige = Button(game);
		actions->addWidget(_lucky, 1);
		actions->addWidget(_prestige, 1);
		body->addLayout(actions);
		connect(_lucky, &QPushButton::clicked, this, [this] { send(QStringLiteral("lucky")); });
		connect(_prestige, &QPushButton::clicked, this, [this] {
			confirm(QStringLiteral("prestige"), QStringLiteral("Поднять престиж"),
				QStringLiteral("Очки, улучшения и карточки сбросятся. Вы получите постоянный бонус к доходу."));
		});
		const auto shop = [this](QString action) {
			return new List(this, [this, action](QString id) {
				send(action, { { QStringLiteral("id"), id } });
			});
		};
		_upgrades = shop(QStringLiteral("upgrade"));
		_cards = shop(QStringLiteral("card"));
		_boosters = shop(QStringLiteral("boost"));
		_quests = new List(this);
		_achievements = new List(this);
		_stats = new List(this);
		const auto profile = new QWidget(this);
		const auto content = new QVBoxLayout(profile);
		content->setContentsMargins(0, 0, 0, 0);
		content->addWidget(Tabs(profile, {
			{ QStringLiteral("Задания"), _quests },
			{ QStringLiteral("Награды"), _achievements },
			{ QStringLiteral("Статистика"), _stats },
		}), 1);
		const auto settings = Button(profile, QStringLiteral("Настройки игры"));
		const auto menu = new QMenu(settings);
		menu->addAction(QStringLiteral("Выбрать фото"), this, &Window::choosePhoto);
		_clearPhoto = menu->addAction(QStringLiteral("Вернуть эмодзи"), this, [this] {
			send(QStringLiteral("image"), { { QStringLiteral("image"), QString() } });
		});
		_clearPhoto->setEnabled(false);
		menu->addSeparator();
		menu->addAction(QStringLiteral("Сбросить прогресс"), this, [this] {
			confirm(QStringLiteral("reset"), QStringLiteral("Сбросить прогресс"),
				QStringLiteral("Очки, улучшения, достижения и престиж будут удалены. Отменить это действие нельзя."));
		});
		settings->setMenu(menu);
		content->addWidget(settings);
		layout->addWidget(Tabs(this, {
			{ QStringLiteral("Игра"), game },
			{ QStringLiteral("Магазин"), Tabs(this, {
				{ QStringLiteral("Улучшения"), _upgrades },
				{ QStringLiteral("Карточки"), _cards },
				{ QStringLiteral("Бустеры"), _boosters },
			}) },
			{ QStringLiteral("Профиль"), profile },
		}), 1);
		connect(&_tick, &QTimer::timeout, this, [this] { send(QStringLiteral("tick")); });
		connect(this, &QDialog::finished, this, [this] { stop(); });
	}

	~Window() override {
		stop();
	}

	void stop() {
		_tick.stop();
		if (auto invoke = std::exchange(_invoke, {})) {
			invoke(QStringLiteral("close"), {});
		}
	}

private:
	void showEvent(QShowEvent *event) override {
		QDialog::showEvent(event);
		_tick.start(1000);
		send(std::exchange(_started, true) ? QStringLiteral("tick") : QStringLiteral("open"));
	}

	void hideEvent(QHideEvent *event) override {
		_tick.stop();
		QDialog::hideEvent(event);
	}

	void choosePhoto() {
		const auto dialog = new QFileDialog(this, QStringLiteral("Выбрать фото"));
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setNameFilter(QStringLiteral("Фото (*.png *.jpg *.jpeg)"));
		connect(dialog, &QFileDialog::fileSelected, this, [this](const QString &path) {
			const auto png = EncodePhoto(path);
			if (png.isEmpty()) {
				_status->setText(QStringLiteral("Нужен PNG или JPEG до 8 МиБ и 4096 × 4096 пикселей"));
				_notice.start();
			} else {
				send(QStringLiteral("image"), { { QStringLiteral("image"), png } });
			}
		});
		dialog->open();
	}

	void confirm(const QString &action, const QString &title, const QString &text) {
		const auto box = new QMessageBox(QMessageBox::Question, title + QChar(u'?'),
			text, QMessageBox::NoButton, this);
		box->setAttribute(Qt::WA_DeleteOnClose);
		const auto accept = box->addButton(title, QMessageBox::AcceptRole);
		box->setDefaultButton(box->addButton(QStringLiteral("Отмена"), QMessageBox::RejectRole));
		connect(box, &QMessageBox::buttonClicked, this, [this, accept, action](QAbstractButton *button) {
			if (button == accept) send(action);
		});
		box->open();
	}

	void send(const QString &action, const QJsonObject &payload = {}) {
		if (!_invoke) return;
		const auto invoke = _invoke;
		const auto guard = QPointer<Window>(this);
		const auto frame = invoke(action, payload);
		if (!guard || !_invoke) return;
		if (frame.isEmpty() || frame.contains(QStringLiteral("error"))) {
			close();
			return;
		}
		const auto text = [&](const char *key) { return frame.value(QLatin1String(key)).toString(); };
		_score->setText(text("score"));
		_income->setText(QStringLiteral("+%1 за клик     ·     +%2 в секунду").arg(text("perClick"), text("perSecond")));
		if (!text("notice").isEmpty()) {
			_status->setText(text("notice"));
			_notice.start();
		} else if (!_notice.isValid() || _notice.elapsed() >= 3200) {
			_status->setText(text("prestige"));
		}
		if (frame.contains(QStringLiteral("image"))) {
			const auto encoded = text("image");
			_target->setPhoto(DecodePhoto(encoded));
			_clearPhoto->setEnabled(!encoded.isEmpty());
		}
		_target->render(text("emoji"), text("gain"));
		_combo->setText(text("combo"));
		_fever->setValue(qRound(1000 * std::clamp(frame.value(QStringLiteral("feverProgress")).toDouble(), 0., 1.)));
		_bonus->setText(text("booster").isEmpty() ? text("fever")
			: QStringLiteral("%1   ·   %2").arg(text("fever"), text("booster")));
		_lucky->setText(QStringLiteral("Сундук  ·  %1").arg(text("luckyCost")));
		_lucky->setEnabled(frame.value(QStringLiteral("canLucky")).toBool());
		_prestige->setText(QStringLiteral("Престиж  ·  %1").arg(text("prestigeCost")));
		_prestige->setEnabled(frame.value(QStringLiteral("canPrestige")).toBool());
		const auto update = [&](const char *key, List *list) {
			const auto items = frame.value(QLatin1String(key));
			if (items.isArray()) list->render(items.toArray());
		};
		update("upgrades", _upgrades);
		update("cards", _cards);
		update("boosters", _boosters);
		update("quests", _quests);
		update("achievements", _achievements);
		update("stats", _stats);
	}

	Invoke _invoke;
	QTimer _tick;
	QElapsedTimer _notice;
	bool _started = false;
	QLabel *_score = nullptr;
	QLabel *_income = nullptr;
	QLabel *_status = nullptr;
	Target *_target = nullptr;
	QLabel *_combo = nullptr;
	QProgressBar *_fever = nullptr;
	QLabel *_bonus = nullptr;
	QPushButton *_lucky = nullptr;
	QPushButton *_prestige = nullptr;
	QAction *_clearPhoto = nullptr;
	List *_upgrades = nullptr;
	List *_cards = nullptr;
	List *_boosters = nullptr;
	List *_quests = nullptr;
	List *_achievements = nullptr;
	List *_stats = nullptr;
};

QPointer<Window> window;

} // namespace

void Show(QWidget *parent, Invoke invoke) {
	if (!parent || !invoke) return;
	if (window && window->parentWidget() != parent) Close();
	if (!window) {
		window = new Window(parent, std::move(invoke));
		QObject::connect(window, &QDialog::finished, window, [] { window.clear(); });
	}
	window->showNormal();
	if (window) {
		window->raise();
		window->activateWindow();
	}
}

void Close() {
	if (window) window->close();
}

} // namespace Plugins::Clicker
