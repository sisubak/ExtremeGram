#include "plugins/components/corner_pet.h"

#include <QtCore/QBuffer>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtCore/QVariantAnimation>
#include <QtCore/QVector>
#include <QtGui/QImageReader>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStyle>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace Plugins::CornerPet {
namespace {

constexpr auto kMaxPets = 5;
constexpr auto kSize = 140;
constexpr auto kLift = 4.;
constexpr int kSleep[] = { 30, 90, 300, 900, 1800 };
struct Interval { int from, to; };
constexpr Interval kIdle[] = { {10, 20}, {20, 35}, {30, 60}, {90, 150}, {300, 600} };
constexpr Interval kMeow[] = { {20, 35}, {40, 60}, {60, 90}, {150, 240}, {400, 600} };
const auto kTriggers = QStringLiteral("кот, мяу, boykisser, cat, meow");

QString Label(const char *en, const char *ru) {
	return QString::fromUtf8(QLocale().language() == QLocale::Russian ? ru : en);
}

QPointF GlobalPosition(const QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->globalPosition();
#else
	return event->screenPos();
#endif
}

// The first kitten uses the original, unsuffixed preference names.
QString Key(const char *name, int index = 0) {
	return QString::fromLatin1(name) + (index
		? QStringLiteral("_%1").arg(index + 1)
		: QString());
}

bool Flag(const QJsonObject &settings, const char *name, bool fallback = true) {
	return settings.value(Key(name)).toBool(fallback);
}

double ReadNumber(const QJsonObject &settings, const QString &key, double fallback) {
	const auto value = settings.value(key);
	// The original editor stores sizes and opacity as text and presets as numbers.
	auto ok = false;
	const auto parsed = value.toString().toDouble(&ok);
	const auto number = ok ? parsed : value.toDouble(fallback);
	return std::isfinite(number) ? number : fallback;
}

int Number(const QJsonObject &settings, const QString &key, int fallback, int min, int max) {
	const auto number = ReadNumber(settings, key, fallback);
	return qRound(std::clamp(number, double(min), double(max)));
}

void StorePosition(QJsonObject &settings, int index, QPointF margin) {
	settings.insert(Key("pos_right_dp", index), margin.x());
	settings.insert(Key("pos_bottom_dp", index), margin.y());
}

enum class Pose { Rest, Meow, Purr, Wink, Sleep };

struct Frame {
	QImage image;
	int delay = 0;
};

// Decode a bounded snapshot. The file may change between selection and startup.
QList<Frame> ReadPicture(const QString &path) {
	constexpr auto maxBytes = 4 * 1024 * 1024;
	constexpr auto maxFrames = 120;
	constexpr auto maxPixels = 3 * 1024 * 1024;
	const auto info = QFileInfo(path);
	if (path.isEmpty() || !info.isAbsolute() || path.startsWith(QStringLiteral("//"))
		|| path.startsWith(QStringLiteral("\\")) || !info.isFile() || info.size() > maxBytes) {
		return {};
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) return {};
	auto bytes = file.read(maxBytes + 1);
	if (bytes.size() > maxBytes || !file.atEnd()) return {};
	const auto format = bytes.startsWith("\x89PNG\r\n\x1a\n") ? "png"
		: bytes.startsWith("\xff\xd8\xff") ? "jpeg"
		: (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a")) ? "gif"
		: (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") ? "webp" : "";
	if (!*format) return {};
	auto buffer = QBuffer(&bytes);
	buffer.open(QIODevice::ReadOnly);
	auto reader = QImageReader(&buffer, format);
	reader.setAutoDetectImageFormat(false);
	reader.setAutoTransform(true);
	const auto size = reader.size();
	if (size.isEmpty() || size.width() > 2048 || size.height() > 2048) return {};
	const auto frames = reader.supportsAnimation() ? reader.imageCount() : 1;
	if (frames < 1 || frames > maxFrames || size.width() * size.height() > maxPixels / frames) return {};
	auto result = QList<Frame>();
	for (auto i = 0; i < frames; ++i) {
		const auto image = reader.read();
		if (image.isNull() || image.width() * qint64(image.height()) > maxPixels / frames) return {};
		result.push_back({ image.convertToFormat(QImage::Format_ARGB32_Premultiplied),
			std::clamp(reader.nextImageDelay(), 40, 60000) });
	}
	return result;
}

void DrawKitten(QPainter &p, const QPalette &palette, Pose pose, double lift) {
	const auto dark = palette.color(QPalette::Window).lightness() < 128;
	const auto ink = QColor(50, 44, 68);
	const auto fur = dark ? QColor(238, 235, 247) : QColor(255, 247, 233);
	const auto shade = QColor(217, 186, 172);
	const auto pink = QColor(251, 144, 156);
	const auto accent = palette.color(QPalette::Highlight);
	const auto outline = QPen(ink, 3., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	const auto asleep = (pose == Pose::Sleep);
	const auto happy = (pose == Pose::Purr || pose == Pose::Meow);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(26, 18, 53, 45));
	p.drawEllipse(QRectF(16, 109, 96, 15));
	p.save();
	p.translate(0., -lift);

	// A hooked tail, tucked paws and a little kerchief in the window accent.
	auto tail = QPainterPath(QPointF(83, 109));
	tail.cubicTo(121, 117, 124, 69, 107, 79);
	p.setPen(QPen(ink, 18., Qt::SolidLine, Qt::RoundCap));
	p.drawPath(tail);
	p.setPen(QPen(shade, 12., Qt::SolidLine, Qt::RoundCap));
	p.drawPath(tail);
	p.setPen(outline);
	p.setBrush(fur);
	p.drawRoundedRect(QRectF(28, 69, 66, 47), 21., 21.);
	for (const auto x : { 33, 66 }) {
		p.drawEllipse(QRectF(x, 102, 23, 16));
	}
	p.setBrush(accent);
	p.drawPolygon(QPolygonF(QVector<QPointF>{ {31, 83}, {90, 83}, {61, 105} }));
	p.translate(0., asleep ? 9. : 0.);
	auto head = QPainterPath(QPointF(14, 62));
	head.quadTo(14, 44, 19, 28);
	head.quadTo(21, 22, 42, 39);
	head.quadTo(60, 34, 78, 39);
	head.quadTo(99, 22, 101, 28);
	head.quadTo(106, 44, 106, 62);
	head.cubicTo(111, 103, 9, 103, 14, 62);
	p.setBrush(fur);
	p.drawPath(head);
	p.setPen(Qt::NoPen);
	p.setBrush(pink);
	p.drawPolygon(QPolygonF(QVector<QPointF>{ {24, 34}, {35, 43}, {21, 50} }));
	p.drawPolygon(QPolygonF(QVector<QPointF>{ {96, 34}, {85, 43}, {99, 50} }));
	for (const auto x : { 28, 92 }) {
		p.drawEllipse(QRectF(x - 7, 69, 14, 6));
	}
	p.setPen(outline);
	for (const auto x : { 39, 81 }) {
		if (asleep || happy || (pose == Pose::Wink && x == 81)) {
			auto lid = QPainterPath(QPointF(x - 7, 63));
			lid.quadTo(x, asleep ? 70 : 53, x + 7, 63);
			p.drawPath(lid);
		} else {
			p.setBrush(ink);
			p.drawEllipse(QRectF(x - 4, 55, 8, 13));
			p.fillRect(QRectF(x - 2, 56, 3, 3), Qt::white);
		}
	}
	if (pose == Pose::Meow) {
		p.setBrush(pink);
		p.drawEllipse(QRectF(55, 69, 10, 12));
	} else {
		auto mouth = QPainterPath(QPointF(51, 71));
		mouth.quadTo(55, 77, 60, 70);
		mouth.quadTo(65, 77, 69, 71);
		p.drawPath(mouth);
	}
	p.setBrush(ink);
	p.drawPolygon(QPolygonF(QVector<QPointF>{ {57, 66}, {63, 66}, {60, 69} }));
	p.restore();
}

void DrawCaption(QPainter &p, const QPalette &palette, Pose pose) {
	p.setRenderHint(QPainter::Antialiasing);
	p.setBrush(palette.color(QPalette::Highlight));
	p.setPen(Qt::NoPen);
	const auto bubble = QRectF(32, 1, 56, 20);
	p.drawRoundedRect(bubble, 10., 10.);
	p.setPen(palette.color(QPalette::HighlightedText));
	auto font = p.font();
	font.setPixelSize(13);
	font.setBold(true);
	p.setFont(font);
	p.drawText(bubble, Qt::AlignCenter, pose == Pose::Sleep ? QStringLiteral("Zzz")
		: (pose == Pose::Purr) ? Label("Purr!", "Мур!") : Label("Meow!", "Мяу!"));
}

class Kitten final : public QWidget {
public:
	Kitten(QWidget *parent, int index, std::function<void(QPointF)> moved)
	: QWidget(parent)
	, _index(index)
	, _moved(std::move(moved)) {
		setObjectName(Key("cornerPet", index));
		setAccessibleName(Label("Corner kitten", "Котёнок в углу"));
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_ShowWithoutActivating);
		setCursor(Qt::PointingHandCursor);
		for (auto timer : { &_sleep, &_idle, &_meow, &_rest, &_cycle }) {
			timer->setSingleShot(true);
		}
		connect(&_cycle, &QTimer::timeout, this, [this] {
			_frame = (_frame + 1) % _frames.size();
			scheduleFrame();
			update();
		});
		connect(&_sleep, &QTimer::timeout, this, [=, this] {
			_idle.stop();
			_meow.stop();
			showPose(Pose::Sleep);
		});
		connect(&_idle, &QTimer::timeout, this, [=, this] {
			if (_pose == Pose::Rest) showPose(Pose::Wink);
			schedule(_idle, kIdle[preset("idle_gif_preset")]);
		});
		connect(&_meow, &QTimer::timeout, this, [=, this] {
			react();
			schedule(_meow, kMeow[preset("idle_meow_preset")]);
		});
		connect(&_rest, &QTimer::timeout, this, [=, this] { showPose(Pose::Rest); });
		_bob.setStartValue(0.);
		_bob.setEndValue(1.);
		_bob.setDuration(650);
		connect(&_bob, &QVariantAnimation::valueChanged, this, [=, this] { update(); });
		connect(&_bob, &QVariantAnimation::stateChanged, this, [this] {
			if (!_frames.isEmpty()) updateMask();
		});
		_flight.setObjectName(QStringLiteral("kittenFlight"));
		_flight.setDuration(8000);
		_flight.setStartValue(0);
		_flight.setEndValue(_flight.duration());
		connect(&_flight, &QVariantAnimation::valueChanged, this, [this](const QVariant &time) {
			advanceFlight(time.toInt());
		});
		parent->installEventFilter(this);
	}

	void configure(const QJsonObject &settings, double scale) {
		_flight.stop();
		_pressed = false;
		_scale = scale;
		_settings = settings;
		const auto path = settings.value(Key("desktop_image_path", _index)).toString();
		if (path != _path) setPicture(path, ReadPicture(path));
		scheduleFrame();
		setAttribute(Qt::WA_TransparentForMouseEvents,
			!flag("tap_enabled") && !flag("petting_enabled") && !flag("dragging_enabled"));
		_alpha = number("alpha_percent", 100, 10, 100) / 100.;
		place();
		if (isVisible()) {
			if (_pose == Pose::Sleep && !flag("sleep_enabled")) showPose(Pose::Rest);
			if (reduced()) _bob.stop();
			scheduleIdle();
		}
		update();
	}

	void setPicture(const QString &path, QList<Frame> frames) {
		_path = path;
		_frames = std::move(frames);
		setToolTip(!_path.isEmpty() && _frames.isEmpty() ? Label(
			"Image unavailable. Choose it again in the kitten settings.",
			"Картинка недоступна. Выберите её заново в настройках котёнка.") : QString());
		_frame = 0;
		scheduleFrame();
		updateMask();
		update();
	}

	bool checkPicture(const QString &path) {
		if (_path != path || _frames.isEmpty() || !QFileInfo(path).isFile()) {
			setPicture(path, ReadPicture(path));
		}
		return !_frames.isEmpty();
	}

	bool moving() const {
		return _flight.state() == QAbstractAnimation::Running
			|| (_pressed && (_drag || _caught));
	}

	QPointF positionMargins() const {
		const auto margin = parentWidget()->rect().bottomRight() - geometry().bottomRight();
		return QPointF(margin) / _scale;
	}

	void react() {
		if (isVisible() && !_pressed && (_pose == Pose::Rest || _pose == Pose::Wink)) {
			showPose(Pose::Meow);
		}
	}

private:
	bool flag(const char *name) const { return Flag(_settings, name); }
	int number(const char *name, int fallback, int minimum, int maximum) const {
		return Number(_settings, Key(name, _index), fallback, minimum, maximum);
	}
	int preset(const char *name) const { return Number(_settings, Key(name), 2, 0, 4); }
	bool reduced() const {
		return Flag(_settings, "reduced_motion", false)
			|| !style()->styleHint(QStyle::SH_Widget_Animate, nullptr, this);
	}

	void schedule(QTimer &timer, Interval interval) {
		timer.start(1000 * QRandomGenerator::global()->bounded(interval.from, interval.to + 1));
	}
	void scheduleFrame() {
		_cycle.stop();
		if (_pose == Pose::Rest || _pose == Pose::Sleep || !isVisible() || reduced()) {
			_frame = 0;
		} else if (_frames.size() > 1) {
			_cycle.start(_frames[_frame].delay);
		}
	}
	void stopIdle() {
		_sleep.stop();
		_idle.stop();
		_meow.stop();
	}
	void scheduleIdle() {
		stopIdle();
		if (_pressed || _pose == Pose::Sleep) return;
		if (flag("sleep_enabled")) _sleep.start(1000 * kSleep[preset("sleep_timeout_preset")]);
		if (flag("idle_gif_enabled")) schedule(_idle, kIdle[preset("idle_gif_preset")]);
		if (flag("idle_meow_enabled")) schedule(_meow, kMeow[preset("idle_meow_preset")]);
	}
	void showPose(Pose pose) {
		_pose = pose;
		_frame = 0;
		scheduleFrame();
		_rest.stop();
		_bob.stop();
		if (pose != Pose::Rest && pose != Pose::Sleep) {
			_rest.start(pose == Pose::Wink ? 800 : 1250);
			if (!reduced()) _bob.start();
		}
		updateMask();
		update();
	}
	bool caption() const {
		return _pose == Pose::Sleep
			|| (_pose == Pose::Purr && flag("pet_notification_enabled"))
			|| (_pose == Pose::Meow && flag("tap_notification_enabled"));
	}
	QRectF pictureBounds(double lift = 0.) const {
		const auto available = QSizeF(width() * 124. / 128., height() * 102. / 128.);
		const auto size = QSizeF(_frames[_frame].image.size()).scaled(available, Qt::KeepAspectRatio);
		auto bounds = QRectF(QPointF(), size);
		bounds.moveCenter(QPointF(width() / 2., height() * (73. - lift) / 128.));
		return bounds;
	}
	void updateMask() {
		// Leave the transparent parts of the overlay available to the chat.
		const auto scale = QTransform::fromScale(width() / 128., height() / 128.);
		auto shape = QRegion();
		if (_frames.isEmpty()) {
			shape = scale.map(QRegion(10, 19, 100, 61) | QRegion(15, 59, 91, 42, QRegion::Ellipse)
				| QRegion(14, 68, 112, 57));
		} else {
			auto bounds = pictureBounds();
			if (_bob.state() == QAbstractAnimation::Running) bounds |= pictureBounds(kLift);
			shape = QRegion(bounds.toAlignedRect());
		}
		if (caption()) shape |= scale.mapRect(QRect(31, 0, 58, 22));
		setMask(shape);
	}
	void place() {
		const auto area = parentWidget()->size();
		const auto dimension = [&](const char *name, int limit) {
			return std::min(limit, qRound(number(name, kSize, 40, 400) * _scale));
		};
		const auto margin = [&](const char *name, int fallback, int limit) {
			const auto dp = ReadNumber(_settings, Key(name, _index), fallback);
			return qRound(std::clamp(dp * _scale, 0., double(limit)));
		};
		const auto w = dimension("width_dp", area.width());
		const auto h = dimension("height_dp", area.height());
		if (moving()) {
			// Saved margins describe the last resting position. Keep an active
			// drag or throw in place and rebase it only if the window shrank.
			const auto target = QPoint(
				std::clamp(x(), 0, area.width() - w),
				std::clamp(y(), 0, area.height() - h));
			if (target != pos()) {
				_origin += target - pos();
				_location = target;
			}
			setGeometry(QRect(target, QSize(w, h)));
			updateMask();
			return;
		}
		const auto rows = std::max(1, int((area.height() / _scale - 56) / (kSize + 12)));
		// Start above the compose field. Keep the unclamped margins across small windows.
		const auto right = margin("pos_right_dp", 16 + (_index / rows) * (kSize + 12), area.width() - w);
		const auto bottom = margin("pos_bottom_dp", 68 + (_index % rows) * (kSize + 12), area.height() - h);
		setGeometry(area.width() - w - right, area.height() - h - bottom, w, h);
		updateMask();
	}
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == parentWidget() && event->type() == QEvent::Resize) place();
		return false;
	}
	void showEvent(QShowEvent *) override {
		scheduleIdle();
		scheduleFrame();
	}
	void hideEvent(QHideEvent *) override {
		const auto interrupted = moving();
		_pressed = false;
		_flight.stop();
		stopIdle();
		showPose(Pose::Rest);
		if (interrupted && parentWidget()) savePosition();
	}
	void paintEvent(QPaintEvent *) override {
		const auto progress = _bob.currentValue().toDouble();
		const auto lift = _bob.state() == QAbstractAnimation::Running
			? kLift * std::abs(std::sin(6.283185307 * progress)) * (1. - progress) : 0.;
		const auto draw = [&](QPainter &p) {
			if (!_frames.isEmpty()) {
				p.setRenderHint(QPainter::SmoothPixmapTransform);
				p.drawImage(pictureBounds(lift), _frames[_frame].image);
			}
			p.scale(width() / 128., height() / 128.);
			if (_frames.isEmpty()) DrawKitten(p, palette(), _pose, lift);
			if (caption()) DrawCaption(p, palette(), _pose);
		};
		auto painter = QPainter(this);
		if (_alpha == 1.) {
			draw(painter);
		} else {
			const auto scale = devicePixelRatioF();
			auto layer = QImage(size() * scale, QImage::Format_ARGB32_Premultiplied);
			layer.setDevicePixelRatio(scale);
			layer.fill(Qt::transparent);
			auto buffer = QPainter(&layer);
			draw(buffer);
			buffer.end();
			painter.setOpacity(_alpha);
			painter.drawImage(0, 0, layer);
		}
	}
	void savePosition() {
		const auto margin = positionMargins();
		StorePosition(_settings, _index, margin);
		_moved(margin);
	}
	void advanceFlight(int time) {
		// Integrate in small steps to keep bounces stable after a slow UI frame.
		while (_elapsed < time) {
			const auto step = std::min(time - _elapsed, 16);
			const auto dt = step / 1000.;
			_elapsed += step;
			_velocity *= std::pow(0.5, dt);
			_location += _velocity * dt;
			const auto collide = [&](qreal &value, qreal &speed, int limit) {
				if (value >= 0 && value <= limit) return;
				value = std::clamp(value, 0., double(limit));
				if (std::abs(speed) > 150 && flag("jelly_bounce_enabled")) _bob.start();
				speed *= -0.6;
			};
			collide(_location.rx(), _velocity.rx(), parentWidget()->width() - width());
			collide(_location.ry(), _velocity.ry(), parentWidget()->height() - height());
			if (std::hypot(_velocity.x(), _velocity.y()) < 40.) break;
		}
		move(_location.toPoint());
		if (time >= _flight.duration() || std::hypot(_velocity.x(), _velocity.y()) < 40.) {
			_flight.stop();
			savePosition();
		}
	}
	void mousePressEvent(QMouseEvent *event) override {
		if (event->button() != Qt::LeftButton) return event->ignore();
		raise();
		_caught = _flight.state() == QAbstractAnimation::Running;
		_flight.stop();
		_velocity = {};
		_lastMove = event->timestamp();
		_lastPoint = GlobalPosition(event);
		stopIdle();
		showPose(Pose::Rest);
		_pressed = true;
		_drag = _stroked = false;
		const auto middle = _frames.isEmpty() ? height() / 2. : pictureBounds().center().y();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const auto local = event->position();
#else
		const auto local = event->localPos();
#endif
		_pet = flag("petting_enabled") && local.y() < middle;
		_turns = _direction = 0;
		_origin = pos();
		_start = _lastPoint.toPoint();
		_lastX = _start.x();
	}
	void mouseMoveEvent(QMouseEvent *event) override {
		if (!_pressed) return;
		const auto global = GlobalPosition(event);
		const auto point = global.toPoint();
		const auto delta = point - _start;
		if (_pet) {
			const auto dx = point.x() - _lastX;
			if (std::abs(dx) < 8 * _scale || std::abs(delta.y()) > 40 * _scale) return;
			const auto direction = dx > 0 ? 1 : -1;
			if (_direction && direction != _direction && ++_turns >= 3) {
				_stroked = true;
				_turns = 0;
				showPose(Pose::Purr);
			}
			_direction = direction;
			_lastX = point.x();
		} else if (flag("dragging_enabled") && (_drag
			|| delta.manhattanLength() >= QApplication::startDragDistance())) {
			_drag = true;
			const auto delay = event->timestamp() - _lastMove;
			if (delay > 0) {
				const auto speed = (global - _lastPoint) * (1000. / delay);
				_velocity = delay > 150 ? QPointF() : _velocity * 0.65 + speed * 0.35;
				_lastMove = event->timestamp();
				_lastPoint = global;
			}
			const auto target = _origin + delta;
			move(std::clamp(target.x(), 0, parentWidget()->width() - width()),
				std::clamp(target.y(), 0, parentWidget()->height() - height()));
		}
	}
	void mouseReleaseEvent(QMouseEvent *event) override {
		if (!_pressed || event->button() != Qt::LeftButton) return;
		_pressed = false;
		scheduleIdle();
		const auto speed = std::hypot(_velocity.x(), _velocity.y());
		if (_drag && flag("throw_enabled") && !reduced() && speed >= 300.
			&& event->timestamp() - _lastMove < 100) {
			_velocity *= std::min(1., 6000. / speed);
			_location = pos();
			_elapsed = 0;
			_flight.start();
			return;
		}
		if (!_drag && !_stroked && flag("tap_enabled")) {
			showPose(Pose::Meow);
		}
		if (_drag || _caught) savePosition();
	}

	const int _index;
	const std::function<void(QPointF)> _moved;
	double _scale = 1.;
	QJsonObject _settings;
	QString _path;
	QList<Frame> _frames;
	int _frame = 0;
	QTimer _cycle{this};
	QTimer _sleep{this}, _idle{this}, _meow{this}, _rest{this};
	QVariantAnimation _bob;
	QVariantAnimation _flight{this};
	QPointF _location, _velocity, _lastPoint;
	quint64 _lastMove = 0;
	int _elapsed = 0;
	bool _caught = false;
	Pose _pose = Pose::Rest;
	double _alpha = 1.;
	QPoint _start, _origin;
	int _lastX = 0, _turns = 0, _direction = 0;
	bool _pressed = false, _drag = false, _pet = false, _stroked = false;
};

class Session final : public QObject {
public:
	Session(QWidget *window, int generation)
	: QObject(window), window(window), generation(generation) {
	}

	void refresh() {
		const auto count = Flag(settings, "enabled")
			? Number(settings, Key("boykisser_count"), 1, 1, kMaxPets) : 0;
		while (pets.size() > count) {
			if (const auto pet = pets.takeLast()) {
				pet->hide();
				pet->deleteLater();
			}
		}
		pets.resize(count);
		for (auto i = 0; i < count; ++i) {
			if (!pets[i]) {
				pets[i] = new Kitten(window, i, [weak = QPointer<Session>(this), i](QPointF margin) {
					if (!weak || !weak->pets.value(i)) return;
					auto next = weak->settings;
					StorePosition(next, i, margin);
					if (!weak->commit(std::move(next)) && weak) {
						if (const auto pet = weak->pets.value(i)) pet->configure(weak->settings, weak->scale);
					}
				});
			}
			const auto pet = pets[i];
			pet->configure(settings, scale);
			pet->show();
			pet->raise();
		}
	}
	// A refresh stops any active drags or throws. Persist all affected kittens
	// in the same write as the edit, except one being explicitly reset.
	void capturePositions(QJsonObject &next, int reset = -1) const {
		for (auto i = 0; i < pets.size(); ++i) {
			const auto pet = pets[i];
			if (i != reset && pet && pet->moving()) {
				StorePosition(next, i, pet->positionMargins());
			}
		}
	}
	[[nodiscard]] bool finishMovement() {
		auto next = settings;
		capturePositions(next);
		return commit(std::move(next));
	}
	bool set(const QString &key, QJsonValue value, const std::function<void()> &rollback = {}) {
		auto next = settings;
		next.insert(key, value);
		capturePositions(next);
		if (!commit(std::move(next), rollback)) return false;
		refresh();
		return true;
	}
	[[nodiscard]] bool commit(QJsonObject next, const std::function<void()> &rollback = {}) {
		if (next == settings) return true;
		if (saving) return false;
		// A save can synchronously change the active Telegram window.
		const auto weak = QPointer<Session>(this);
		const auto callback = save;
		saving = true;
		const auto accepted = !callback || callback(next);
		if (!weak) return false;
		saving = false;
		if (!accepted) {
			if (rollback) rollback();
			return false;
		}
		settings = std::move(next);
		return true;
	}

	QWidget *const window;
	const int generation;
	double scale = 1.;
	QJsonObject settings;
	Save save;
	bool saving = false;
	QVector<QPointer<Kitten>> pets;
	QPointer<QDialog> dialog;
	std::function<void()> syncPicture;
};

QPointer<Session> current;

void BuildSettings(Session *session, QDialog *dialog) {
	dialog->setWindowTitle(QStringLiteral("Boykisser Corner"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	auto layout = new QVBoxLayout(dialog);
	auto tabs = new QTabWidget(dialog);
	layout->addWidget(tabs);
	const auto page = [=](const QString &title) {
		auto body = new QWidget(tabs);
		tabs->addTab(body, title);
		auto form = new QFormLayout(body);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		return form;
	};
	const auto check = [=](QFormLayout *form, const char *name, const QString &label, bool fallback = true) {
		auto control = new QCheckBox(label);
		control->setObjectName(Key(name));
		control->setChecked(Flag(session->settings, name, fallback));
		form->addRow(control);
		QObject::connect(control, &QCheckBox::toggled, session, [=](bool enabled) {
			session->set(Key(name), enabled, [=] {
				const auto blocker = QSignalBlocker(control);
				control->setChecked(Flag(session->settings, name, fallback));
			});
		});
		return control;
	};
	const auto depends = [](QCheckBox *condition, QWidget *target) {
		target->setEnabled(condition->isChecked());
		QObject::connect(condition, &QCheckBox::toggled, target, [=] {
			target->setEnabled(condition->isChecked());
		});
	};
	const auto spin = [](QFormLayout *form, const char *name, const QString &label, int min, int max) {
		auto control = new QSpinBox();
		control->setObjectName(Key(name));
		control->setRange(min, max);
		control->setKeyboardTracking(false);
		form->addRow(label, control);
		return control;
	};
	auto appearance = page(Label("Appearance", "Вид"));
	check(appearance, "enabled", Label("Show kittens", "Показывать котят"));
	auto count = spin(appearance, "boykisser_count", Label("Kittens", "Количество"), 1, kMaxPets);
	count->setValue(Number(session->settings, Key("boykisser_count"), 1, 1, kMaxPets));
	auto selected = new QComboBox();
	selected->setObjectName(QStringLiteral("kittenIndex"));
	appearance->addRow(Label("Edit", "Настроить"), selected);
	const auto populate = [=](int size) {
		while (selected->count() > size) selected->removeItem(selected->count() - 1);
		while (selected->count() < size) {
			selected->addItem(Label("Kitten %1", "Котёнок %1").arg(selected->count() + 1));
		}
		selected->setEnabled(size > 1);
	};
	populate(count->value());
	QObject::connect(count, qOverload<int>(&QSpinBox::valueChanged), session, [=](int size) {
		if (session->set(Key("boykisser_count"), size, [=] {
			const auto blocker = QSignalBlocker(count);
			count->setValue(Number(session->settings, Key("boykisser_count"), 1, 1, kMaxPets));
		})) populate(size);
	});
	const auto dimension = [=](const char *key, const QString &label, bool opacity = false) {
		auto field = spin(appearance, key, label, opacity ? 10 : 40, opacity ? 100 : 400);
		field->setSuffix(opacity ? QStringLiteral(" %") : QStringLiteral(" dp"));
		if (!opacity) field->setToolTip(Label(
			"Size at 100% interface scale", "Размер при масштабе интерфейса 100%"));
		const auto reload = [=](int index) {
			const auto blocker = QSignalBlocker(field);
			field->setValue(Number(session->settings, Key(key, index), opacity ? 100 : kSize,
				field->minimum(), field->maximum()));
		};
		reload(0);
		QObject::connect(selected, qOverload<int>(&QComboBox::currentIndexChanged), session, reload);
		QObject::connect(field, qOverload<int>(&QSpinBox::valueChanged), session, [=](int value) {
			const auto index = selected->currentIndex();
			session->set(Key(key, index), QString::number(value), [=] { reload(index); });
		});
	};
	dimension("width_dp", Label("Width", "Ширина"));
	dimension("height_dp", Label("Height", "Высота"));
	dimension("alpha_percent", Label("Opacity", "Непрозрачность"), true);
	auto choose = new QPushButton(Label("Choose image or GIF…", "Выбрать картинку или GIF…"));
	choose->setObjectName(QStringLiteral("choosePicture"));
	auto notice = new QLabel(Label(
		"Image unavailable. Choose the file again or use the built-in kitten.",
		"Картинка недоступна. Выберите файл заново или верните встроенного котёнка."));
	notice->setObjectName(QStringLiteral("pictureUnavailable"));
	notice->setWordWrap(true);
	auto watcher = new QFileSystemWatcher(dialog);
	auto original = new QPushButton(Label("Use built-in kitten", "Вернуть котёнка"));
	original->setObjectName(QStringLiteral("resetPicture"));
	appearance->addRow(notice);
	appearance->addRow(choose);
	appearance->addRow(original);
	const auto syncPicture = [=] {
		const auto index = selected->currentIndex();
		const auto path = session->settings.value(Key("desktop_image_path", index)).toString();
		const auto pet = session->pets.value(index);
		const auto loaded = !path.isEmpty() && (pet
			? pet->checkPicture(path)
			: !ReadPicture(path).isEmpty());
		const auto missing = !path.isEmpty() && !loaded;
		const auto watched = watcher->files();
		if (!watched.isEmpty() && (!loaded || !watched.contains(path))) watcher->removePaths(watched);
		if (loaded && !watched.contains(path)) watcher->addPath(path);
		notice->setVisible(missing);
		choose->setText(missing
			? Label("Choose image again…", "Выбрать картинку заново…")
			: Label("Choose image or GIF…", "Выбрать картинку или GIF…"));
		choose->setToolTip(QFileInfo(path).fileName());
		original->setEnabled(!path.isEmpty());
	};
	session->syncPicture = syncPicture;
	QObject::connect(watcher, &QFileSystemWatcher::fileChanged, session, [=](const QString &path) {
		const auto index = selected->currentIndex();
		if (session->settings.value(Key("desktop_image_path", index)).toString() != path) return;
		if (const auto pet = session->pets.value(index)) pet->setPicture(path, ReadPicture(path));
		syncPicture();
	});
	QObject::connect(selected, qOverload<int>(&QComboBox::currentIndexChanged), session, syncPicture);
	QObject::connect(original, &QPushButton::clicked, session, [=] {
		if (session->set(Key("desktop_image_path", selected->currentIndex()), QString())) {
			syncPicture();
		}
	});
	QObject::connect(choose, &QPushButton::clicked, session, [=] {
		const auto index = selected->currentIndex();
		auto picker = new QFileDialog(dialog);
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->setWindowTitle(choose->text());
		picker->setFileMode(QFileDialog::ExistingFile);
		picker->setNameFilter(QStringLiteral("PNG, JPEG, GIF, WebP (*.png *.jpg *.jpeg *.gif *.webp)"));
		QObject::connect(picker, &QFileDialog::fileSelected, session, [=](const QString &path) {
			auto frames = ReadPicture(path);
			if (frames.isEmpty()) {
				auto warning = new QMessageBox(QMessageBox::Warning, dialog->windowTitle(), Label(
					"Choose a readable PNG, JPEG, GIF or WebP. Limits are 4 MiB, 2048 × 2048, 120 frames and 3 megapixels across all frames.",
					"Выберите читаемый PNG, JPEG, GIF или WebP. Ограничения — 4 МиБ, 2048 × 2048, 120 кадров и 3 мегапикселя на все кадры."),
					QMessageBox::Ok, dialog);
				warning->setAttribute(Qt::WA_DeleteOnClose);
				warning->open();
				return;
			}
			auto next = session->settings;
			next.insert(Key("desktop_image_path", index), path);
			if (!session->commit(std::move(next))) return;
			if (const auto pet = session->pets.value(index)) pet->setPicture(path, std::move(frames));
			syncPicture();
		});
		picker->open();
	});
	auto reset = new QPushButton(Label("Reset position", "Сбросить позицию"));
	reset->setObjectName(QStringLiteral("resetPosition"));
	appearance->addRow(reset);
	QObject::connect(reset, &QPushButton::clicked, session, [=] {
		const auto i = selected->currentIndex();
		auto next = session->settings;
		next.remove(Key("pos_right_dp", i));
		next.remove(Key("pos_bottom_dp", i));
		session->capturePositions(next, i);
		if (session->commit(std::move(next))) session->refresh();
	});

	auto behavior = page(Label("Interaction", "Реакции"));
	auto tap = check(behavior, "tap_enabled", Label("React to clicks", "Реагировать на нажатия"));
	depends(tap, check(behavior, "tap_notification_enabled", Label("Show “Meow!”", "Показывать «Мяу!»")));
	auto pet = check(behavior, "petting_enabled", Label("Stroke the head back and forth", "Гладить по голове вправо и влево"));
	depends(pet, check(behavior, "pet_notification_enabled", Label("Show “Purr!”", "Показывать «Мур!»")));
	auto messages = check(behavior, "message_reaction_enabled", Label("React to words in chat", "Реагировать на слова в чате"), false);
	depends(messages, check(behavior, "react_own_messages", Label("Include my messages", "Включая мои сообщения")));
	auto words = new QLineEdit(session->settings.value(Key("trigger_words")).toString(kTriggers));
	words->setObjectName(Key("trigger_words"));
	words->setMaxLength(1024);
	behavior->addRow(Label("Words, comma separated", "Слова через запятую"), words);
	depends(messages, words);
	QObject::connect(words, &QLineEdit::editingFinished, session, [=] {
		session->set(Key("trigger_words"), words->text(), [=] {
			words->setText(session->settings.value(Key("trigger_words")).toString(kTriggers));
		});
	});

	auto motion = page(Label("Movement", "Движение"));
	auto drag = check(motion, "dragging_enabled", Label("Drag by the lower half", "Перетаскивать за нижнюю часть"));
	auto toss = check(motion, "throw_enabled", Label("Throw on a quick drag", "Бросать при быстром движении"));
	auto bounce = check(motion, "jelly_bounce_enabled", Label("Hop on impact", "Подпрыгивать при столкновении"));
	auto reduce = check(motion, "reduced_motion", Label("Reduce motion and pause GIFs", "Уменьшить движение и остановить GIF"), false);
	const auto syncMotion = [=] {
		toss->setEnabled(drag->isChecked() && !reduce->isChecked());
		bounce->setEnabled(toss->isEnabled() && toss->isChecked());
	};
	syncMotion();
	for (auto box : { drag, toss, reduce }) {
		QObject::connect(box, &QCheckBox::toggled, session, syncMotion);
	}

	auto idle = page(Label("Idle", "Покой"));
	const auto selector = [=](QCheckBox *toggle, const char *key, const Interval *intervals) {
		auto combo = new QComboBox();
		combo->setObjectName(Key(key));
		for (auto i = 0; i != 5; ++i) {
			combo->addItem(intervals ? Label("%1–%2 s", "%1–%2 с").arg(intervals[i].from).arg(intervals[i].to)
				: Label("%1 s", "%1 с").arg(kSleep[i]));
		}
		combo->setCurrentIndex(Number(session->settings, Key(key), 2, 0, 4));
		idle->addRow(intervals ? Label("Interval", "Интервал") : Label("After", "Через"), combo);
		depends(toggle, combo);
		QObject::connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), session, [=](int index) {
			session->set(Key(key), index, [=] {
				const auto blocker = QSignalBlocker(combo);
				combo->setCurrentIndex(Number(session->settings, Key(key), 2, 0, 4));
			});
		});
	};
	selector(check(idle, "idle_gif_enabled", Label("Wink occasionally", "Иногда подмигивать")), "idle_gif_preset", kIdle);
	selector(check(idle, "idle_meow_enabled", Label("Meow occasionally", "Иногда мяукать")), "idle_meow_preset", kMeow);
	selector(check(idle, "sleep_enabled", Label("Sleep when idle", "Засыпать без внимания")), "sleep_timeout_preset", nullptr);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
	buttons->button(QDialogButtonBox::Close)->setText(Label("Close", "Закрыть"));
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
}

void CloseSession(QJsonObject *sameOwner = nullptr) {
	if (!current) return;
	const auto session = current;
	current.clear();
	const auto dialog = session->dialog;
	const auto pets = session->pets;
	// The caller may already have copied the old settings for a new window.
	// Never forward a position to a different plugin or overwrite a newer edit.
	if (!sameOwner || *sameOwner == session->settings) {
		if (session->finishMovement() && sameOwner) *sameOwner = session->settings;
	}
	delete session.data();
	if (dialog) dialog->close();
	for (const auto &pet : pets) {
		if (pet) {
			pet->hide();
			pet->deleteLater();
		}
	}
}

} // namespace

void Attach(QWidget *parent, QJsonObject settings, Save save, int scalePercent, int generation) {
	if (current && (current->window != parent || current->generation != generation)) {
		const auto guard = QPointer<QWidget>(parent);
		CloseSession(generation && current->generation == generation ? &settings : nullptr);
		if (current || !guard) return;
	}
	if (!parent) return;
	const auto fresh = !current;
	if (fresh) current = new Session(parent, generation);
	const auto scale = (scalePercent > 0) ? (scalePercent / 100.) : 1.;
	if (!fresh && current->scale != scale && current->settings == settings) {
		const auto session = current;
		if (session->finishMovement()) settings = session->settings;
		if (!session || session != current) return;
	}
	current->save = std::move(save);
	if (fresh || current->settings != settings || current->scale != scale) {
		current->scale = scale;
		current->settings = std::move(settings);
		current->refresh();
		if (current->dialog) current->syncPicture();
	}
}

void ShowSettings(QWidget *parent) {
	if (!current) return;
	if (!current->dialog) {
		current->dialog = new QDialog(parent ? parent : current->window);
		// A settings window may outlive the chat that owns this session.
		QObject::connect(current, &QObject::destroyed, current->dialog, &QObject::deleteLater);
		BuildSettings(current, current->dialog);
	}
	current->syncPicture();
	current->dialog->show();
	current->dialog->raise();
	current->dialog->activateWindow();
}

void React(const QString &text, bool outgoing) {
	if (!current || current->pets.isEmpty() || text.isEmpty()
		|| !Flag(current->settings, "message_reaction_enabled", false)
		|| (outgoing && !Flag(current->settings, "react_own_messages"))) return;
	const auto words = current->settings.value(Key("trigger_words")).toString(kTriggers);
	for (const auto &part : words.left(1024).split(QLatin1Char(','))) {
		const auto word = part.trimmed();
		if (word.isEmpty() || !text.contains(word, Qt::CaseInsensitive)) continue;
		for (const auto &pet : current->pets) {
			if (pet) pet->react();
		}
		break;
	}
}

void Close() {
	CloseSession();
}

} // namespace Plugins::CornerPet
