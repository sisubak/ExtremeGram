/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/components/cubes.h"

#include <QtCore/QBuffer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtGui/QImageReader>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QQuaternion>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyle>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Plugins::Cubes {
namespace {

constexpr auto kLimit = 8;
constexpr auto kComposeMargin = 75;
constexpr auto kInterval = 16;
constexpr auto kMaxTicks = 6000 / kInterval;
constexpr auto kDragPanel = -2;
constexpr auto kNoDrag = -1;
constexpr auto kTextureSide = 384;
constexpr auto kMaxEncodedSize = 896 * 1024;
const auto kTextureKey = QStringLiteral("cube_texture_png");
const auto kMotionKey = QStringLiteral("cube_motion");

[[nodiscard]] QString Label(const char *en, const char *ru) {
	return QString::fromUtf8(QLocale().language() == QLocale::Russian ? ru : en);
}

[[nodiscard]] QImage ReadTexture(const QString &path) {
	const auto file = QFileInfo(path);
	if (!file.isFile() || file.size() > 8 * 1024 * 1024) {
		return {};
	}
	auto reader = QImageReader(path);
	const auto format = reader.format();
	if (format != "jpeg" && format != "png" && format != "webp") {
		return {};
	}
	const auto size = reader.size();
	if (size.isEmpty() || size.width() > 4096 || size.height() > 4096) {
		return {};
	}
	reader.setAutoTransform(true);
	const auto side = std::min(size.width(), size.height());
	reader.setClipRect(QRect(
		(size.width() - side) / 2,
		(size.height() - side) / 2,
		side,
		side));
	if (side > kTextureSide) {
		reader.setScaledSize(QSize(kTextureSide, kTextureSide));
	}
	const auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
	if (image.isNull() || image.width() != image.height() || image.width() > kTextureSide) {
		return {};
	}
	// Keep only pixels, without the file name, EXIF or other image metadata.
	return QImage(image.constBits(), image.width(), image.height(),
		image.bytesPerLine(), image.format()).copy();
}

[[nodiscard]] QString EncodeTexture(const QImage &image) {
	auto buffer = QBuffer();
	if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
		return {};
	}
	const auto encoded = buffer.data().toBase64();
	return (encoded.size() <= kMaxEncodedSize) ? QString::fromLatin1(encoded) : QString();
}

[[nodiscard]] QImage RestoreTexture(const QString &encoded) {
	if (encoded.isEmpty() || encoded.size() > kMaxEncodedSize) {
		return {};
	}
	auto bytes = QByteArray::fromBase64(
		encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
	auto buffer = QBuffer(&bytes);
	if (bytes.isEmpty() || !buffer.open(QIODevice::ReadOnly)) {
		return {};
	}
	auto reader = QImageReader(&buffer, "png");
	reader.setAutoDetectImageFormat(false);
	const auto size = reader.size();
	if (size.isEmpty() || size.width() != size.height() || size.width() > kTextureSide) {
		return {};
	}
	return reader.read();
}

struct Cube {
	QPointF center;
	QPointF speed;
	QPointF angles;
	QPointF spin;
	QImage texture;
	QRegion shape;
	std::array<QPolygonF, 6> faces;

	void kick(QPointF impulse) {
		speed += impulse;
		spin += QPointF(-impulse.y(), impulse.x()) * .35;
		spin.setX(std::clamp(spin.x(), -8., 8.));
		spin.setY(std::clamp(spin.y(), -8., 8.));
	}

	void project(int radius) {
		const auto rotation = QQuaternion::fromEulerAngles(
			angles.x(), angles.y(), 0.f);
		auto vertices = std::array<QPointF, 8>();
		for (auto i = 0; i != 8; ++i) {
			const auto v = rotation.rotatedVector(QVector3D(
				((i + 1) & 2) ? 1.f : -1.f,
				(i & 2) ? 1.f : -1.f,
				(i & 4) ? -1.f : 1.f));
			vertices[i] = center + v.toPointF() * (5. * radius / (10. - v.z()));
		}
		// Clockwise winding faces the camera in screen coordinates.
		static constexpr int indices[][4] = {
			{ 0, 1, 2, 3 }, { 1, 5, 6, 2 }, { 4, 5, 1, 0 },
			{ 3, 2, 6, 7 }, { 4, 0, 3, 7 }, { 5, 4, 7, 6 },
		};
		shape = {};
		for (auto i = 0; i != 6; ++i) {
			auto &face = faces[i];
			face.clear();
			for (const auto j : indices[i]) {
				face << vertices[j];
			}
			const auto a = face[1] - face[0];
			const auto b = face[2] - face[0];
			if (a.x() * b.y() <= a.y() * b.x()) {
				face.clear();
			} else {
				shape += QRegion(face.toPolygon());
			}
		}
	}

	void paint(QPainter &p, const QPalette &colors) const {
		for (auto i = 0; i != 6; ++i) {
			auto transform = QTransform();
			if (faces[i].isEmpty() || !QTransform::squareToQuad(faces[i], transform)) {
				continue;
			}
			p.setTransform(transform);
			const auto rect = QRectF(0., 0., 1., 1.);
			const auto base = colors.highlight().color();
			auto gradient = QLinearGradient(0., 0., .8, 1.);
			gradient.setColorAt(0., base.lighter(128));
			gradient.setColorAt(1., base.darker(112));
			p.fillRect(rect, gradient);
			if (texture.isNull()) {
				// Opposite faces of a die sum to seven.
				p.setBrush(colors.highlightedText());
				p.setPen(Qt::NoPen);
				const auto pip = [&](double x, double y) {
					p.drawEllipse(QPointF(x, y), .085, .085);
				};
				if (i % 2 == 0) {
					pip(.5, .5);
				}
				if (i >= 1) {
					pip(.25, .25);
					pip(.75, .75);
				}
				if (i >= 3) {
					pip(.25, .75);
					pip(.75, .25);
				}
				if (i == 5) {
					pip(.25, .5);
					pip(.75, .5);
				}
			} else {
				p.drawImage(rect, texture);
			}
			const auto offset = faces[i].boundingRect().center() - center;
			const auto shade = std::clamp(
				int(offset.x() * .9 + offset.y() * 1.4) + 35, 0, 100);
			p.fillRect(rect, QColor(0, 0, 0, shade));
			p.setBrush(Qt::NoBrush);
			p.setPen(QPen(QColor(255, 255, 255, 130), .018));
			p.drawRect(rect);
			p.resetTransform();
		}
	}
};

class Scene final : public QWidget {
public:
	explicit Scene(QWidget *parent)
	: QWidget(parent)
	, _panel(new QFrame(this))
	, _title(new QLabel(_panel))
	, _motion(new QCheckBox(Label("Motion", "Движение"), _panel))
	, _add(new QPushButton(Label("Add cube", "Создать"), _panel))
	, _texture(new QPushButton(Label("Texture…", "Текстура…"), _panel))
	, _reset(new QPushButton(Label("Reset", "Сброс"), _panel)) {
		setObjectName(QStringLiteral("cubesOverlay"));
		setGeometry(parent->rect());
		_panel->setObjectName(QStringLiteral("cubePanel"));
		_add->setObjectName(QStringLiteral("addCube"));
		_texture->setObjectName(QStringLiteral("cubeTexture"));
		_texture->setToolTip(Label(
			"Choose a picture for new cubes.",
			"Выберите картинку для новых кубиков."));
		_reset->setObjectName(QStringLiteral("resetCubes"));
		_reset->setToolTip(Label(
			"Remove all cubes and the saved picture.",
			"Удалить все кубики и сохранённую картинку."));
		_panel->setStyleSheet(QStringLiteral(
			"#cubePanel { background: palette(window); border-radius: 10px;"
			" border: 1px solid palette(midlight); }"
			"QPushButton { border: 1px solid palette(midlight); border-radius: 6px;"
			" padding: 6px 10px; background: palette(button); }"
			"QPushButton:hover, QPushButton:focus { border-color: palette(highlight); }"
			"QPushButton:pressed { background: palette(midlight); }"
			"#addCube:enabled { background: palette(highlight);"
			" border-color: palette(highlight); color: palette(highlighted-text); }"
			"#addCube:pressed, #addCube:focus { border-color: palette(highlighted-text); }"));
		_title->setCursor(Qt::SizeAllCursor);
		_title->setToolTip(Label(
			"Drag a cube to throw it. Right-click it to remove it.",
			"Перетащите кубик, чтобы бросить. Правая кнопка мыши удаляет его."));
		auto font = _title->font();
		font.setBold(true);
		_title->setFont(font);
		const auto close = new QToolButton(_panel);
		close->setAutoRaise(true);
		close->setText(QStringLiteral("×"));
		close->setToolTip(Label("Hide controls", "Скрыть панель"));
		close->setAccessibleName(close->toolTip());
		// Keep typing in the chat after clicking a control. Tab still works.
		for (const auto button : _panel->findChildren<QAbstractButton*>()) {
			button->setFocusPolicy(Qt::TabFocus);
		}
		const auto layout = new QVBoxLayout(_panel);
		const auto header = new QHBoxLayout();
		header->addWidget(_title, 1);
		header->addWidget(_motion);
		header->addWidget(close);
		layout->addLayout(header);
		const auto buttons = new QHBoxLayout();
		buttons->addWidget(_add);
		buttons->addWidget(_texture);
		buttons->addWidget(_reset);
		layout->addLayout(buttons);
		connect(close, &QToolButton::clicked, this, [this] {
			_panel->hide();
			refresh();
		});
		connect(_add, &QPushButton::clicked, this, [this] { add(); });
		connect(_texture, &QPushButton::clicked, this, [this] { chooseTexture(); });
		connect(_reset, &QPushButton::clicked, this, [this] {
			auto next = _settings;
			next.remove(kTextureKey);
			if (!saveSettings(std::move(next))) {
				return;
			}
			endDrag();
			_cubes.clear();
			setTexture({});
			refresh();
		});
		connect(_motion, &QCheckBox::toggled, this, [this](bool enabled) {
			auto next = _settings;
			next.insert(kMotionKey, enabled);
			if (!saveSettings(std::move(next))) {
				const auto blocker = QSignalBlocker(_motion);
				_motion->setChecked(!enabled);
				return;
			}
			wake();
		});
		connect(&_timer, &QTimer::timeout, this, [this] { tick(); });
		parent->installEventFilter(this);
		refresh();
		_panel->adjustSize();
		_panel->move((width() - _panel->width()) / 2, height() / 8);
	}

	void open(bool reducedMotion, const QJsonObject &settings, Save save) {
		if (save || _save || !settings.isEmpty()) {
			if (_settings.value(kTextureKey) != settings.value(kTextureKey)) {
				setTexture(RestoreTexture(settings.value(kTextureKey).toString()));
			}
			_settings = settings;
			_save = std::move(save);
		}
		const auto enabled = !reducedMotion && _settings.value(kMotionKey).toBool(
			style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0);
		const auto changed = (_motion->isChecked() != enabled);
		const auto blocker = QSignalBlocker(_motion);
		_motion->setChecked(enabled);
		_panel->show();
		refresh();
		if (changed) {
			wake();
		}
		raise();
	}

private:
	void notify(const QString &text) const {
		QToolTip::showText(_texture->mapToGlobal(_texture->rect().bottomLeft()), text, _texture);
	}

	[[nodiscard]] bool saveSettings(QJsonObject next) {
		if (next == _settings) {
			return true;
		}
		if (_save && !_save(next)) {
			notify(Label("Could not save cube settings.", "Не удалось сохранить настройки кубиков."));
			return false;
		}
		_settings = std::move(next);
		return true;
	}

	void setTexture(QImage image) {
		_image = std::move(image);
		_texture->setIcon(_image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(_image)));
	}

	void chooseTexture() {
		const auto dialog = new QFileDialog(this, _texture->text());
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setSupportedSchemes({ QStringLiteral("file") });
		dialog->setNameFilter(QStringLiteral("PNG, JPEG, WebP (*.png *.jpg *.jpeg *.webp)"));
		connect(dialog, &QFileDialog::fileSelected, this, [this](const QString &path) {
			const auto image = ReadTexture(path);
			const auto encoded = image.isNull() ? QString() : EncodeTexture(image);
			if (encoded.isEmpty()) {
				notify(Label(
					"Choose a valid image up to 8 MB and 4096 × 4096 px.",
					"Выберите изображение до 8 МБ и 4096 × 4096 пикселей."));
				return;
			}
			auto next = _settings;
			next.insert(kTextureKey, encoded);
			if (!saveSettings(std::move(next))) {
				return;
			}
			setTexture(image);
			refresh();
			notify(Label("Picture ready for new cubes.", "Картинка готова для новых кубиков."));
		});
		dialog->open();
	}

	void add() {
		if (_cubes.size() >= kLimit) {
			return;
		}
		const auto n = int(_cubes.size());
		const auto step = std::max(1, int(_radius * 1.6));
		const auto columns = std::max(1, std::min(5, width() / step));
		const auto column = n % columns;
		const auto offset = (column % 2 ? 1 : -1) * ((column + 1) / 2);
		auto cube = Cube();
		cube.texture = _image;
		cube.center = QPointF(
			_panel->geometry().center().x() + offset * step,
			_panel->geometry().bottom() + _radius + step * (n / columns));
		cube.angles = QPointF(-22., 32. + 90 * (n % 4));
		if (_motion->isChecked()) {
			cube.speed = QPointF(n % 2 ? -1. : 1., 0.);
			cube.spin = QPointF(1.4, n % 2 ? -2. : 2.);
		}
		_cubes.push_back(cube);
		refresh();
		wake();
	}

	[[nodiscard]] int playHeight() const {
		return height() - std::min(kComposeMargin, height() / 4);
	}

	void refresh() {
		const auto count = int(_cubes.size());
		_title->setText(Label("3D Cubes  %1/%2", "3D Кубики  %1/%2").arg(count).arg(kLimit));
		_add->setEnabled(count < kLimit);
		_reset->setEnabled(count || _settings.contains(kTextureKey));
		_panel->adjustSize();
		_panel->move(
			std::clamp(_panel->x(), 0, std::max(0, width() - _panel->width())),
			std::clamp(_panel->y(), 0, std::max(0, playHeight() - _panel->height())));
		_radius = std::max(1, std::min({
			4 * fontMetrics().height(), width() / 2, playHeight() / 2 }));
		if (!count) {
			_timer.stop();
		}
		redraw();
	}

	[[nodiscard]] QPointF bounded(QPointF center) const {
		return QPointF(
			std::clamp(center.x(), double(_radius), double(std::max(_radius, width() - _radius))),
			std::clamp(center.y(), double(_radius), double(std::max(_radius, playHeight() - _radius))));
	}

	void redraw() {
		auto mask = _panel->isHidden() ? QRegion() : QRegion(_panel->geometry());
		for (auto &cube : _cubes) {
			cube.center = bounded(cube.center);
			cube.project(_radius);
			mask += cube.shape;
		}
		// Leave the rest of the chat available to pointer and wheel events.
		if (mask.isEmpty()) {
			hide();
		} else {
			setMask(mask);
			show();
			update();
		}
	}

	void wake() {
		if (_motion->isChecked() && isVisible() && !_cubes.isEmpty()) {
			_ticksLeft = kMaxTicks;
			_timer.start(kInterval);
		} else {
			_timer.stop();
		}
	}

	void tick() {
		const auto floor = playHeight() - _radius;
		auto moving = false;
		for (auto i = 0; i != _cubes.size(); ++i) {
			if (i == _drag) {
				continue;
			}
			auto &cube = _cubes[i];
			cube.speed.ry() += _radius * .018;
			cube.center += cube.speed;
			cube.angles += cube.spin;
			cube.spin *= .98;
			if (cube.center.x() < _radius || cube.center.x() > width() - _radius) {
				cube.speed.rx() *= -.55;
				cube.spin.ry() *= -.7;
			}
			if (cube.center.y() < _radius || cube.center.y() >= floor) {
				cube.speed.ry() *= -.55;
				cube.speed.rx() *= .8;
				cube.spin *= .75;
				if (cube.center.y() >= floor && cube.speed.manhattanLength() < 1.5) {
					cube.speed = cube.spin = {};
				}
			}
			moving |= !cube.speed.isNull();
		}
		moving |= resolveContacts();
		redraw();
		if (!moving || !--_ticksLeft) {
			_timer.stop();
		}
	}

	[[nodiscard]] bool resolveContacts() {
		auto moving = false;
		for (auto i = 0; i != _cubes.size(); ++i) {
			for (auto j = i + 1; j != _cubes.size(); ++j) {
				auto &a = _cubes[i];
				auto &b = _cubes[j];
				const auto delta = b.center - a.center;
				const auto distance = std::hypot(delta.x(), delta.y());
				const auto overlap = 1.45 * _radius - distance;
				if (overlap <= 0.) {
					continue;
				}
				const auto normal = distance ? delta / distance : QPointF(1., 0.);
				const auto weight = (_drag == i || _drag == j) ? 1. : .5;
				const auto impact = _motion->isChecked()
					? std::max(0., QPointF::dotProduct(a.speed - b.speed, normal))
					: 0.;
				const auto push = normal * (weight * overlap);
				const auto impulse = normal * (weight * 1.45 * impact);
				if (_drag != i) {
					a.center -= push;
					a.kick(-impulse);
				}
				if (_drag != j) {
					b.center += push;
					b.kick(impulse);
				}
				moving |= overlap > .5 || impact > 0.;
			}
		}
		return moving;
	}

	bool event(QEvent *event) override {
		if ((event->type() == QEvent::WindowDeactivate
				|| event->type() == QEvent::UngrabMouse) && _drag != kNoDrag) {
			const auto dropped = (_drag >= 0);
			endDrag();
			if (dropped) {
				wake();
			}
		}
		return QWidget::event(event);
	}

	bool eventFilter(QObject *object, QEvent *event) override {
		if (object == parentWidget()) {
			if (event->type() == QEvent::Resize) {
				setGeometry(parentWidget()->rect());
				refresh();
				wake();
			} else if (event->type() == QEvent::Hide) {
				_timer.stop();
				endDrag();
			} else if (event->type() == QEvent::Show) {
				wake();
			}
		}
		return QWidget::eventFilter(object, event);
	}

	void changeEvent(QEvent *event) override {
		QWidget::changeEvent(event);
		if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
			refresh();
		}
	}

	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		for (const auto &cube : _cubes) {
			cube.paint(p, palette());
		}
	}

	void mousePressEvent(QMouseEvent *event) override {
		if (_drag != kNoDrag) {
			return;
		}
		_last = event->pos();
		if (!_panel->isHidden() && _panel->geometry().contains(_last)) {
			if (event->button() == Qt::LeftButton) {
				_drag = kDragPanel;
			}
			return;
		}
		for (auto i = int(_cubes.size()); i-- > 0;) {
			if (!_cubes[i].shape.contains(_last)) {
				continue;
			}
			if (event->button() == Qt::RightButton) {
				_cubes.removeAt(i);
				refresh();
				wake();
			} else if (event->button() == Qt::LeftButton) {
				_cubes.move(i, _cubes.size() - 1);
				_drag = int(_cubes.size()) - 1;
				_cubes[_drag].speed = _cubes[_drag].spin = {};
				_throwSpeed = {};
				_dragTime.start();
				setCursor(Qt::ClosedHandCursor);
				update();
			}
			break;
		}
	}

	void mouseMoveEvent(QMouseEvent *event) override {
		const auto delta = event->pos() - _last;
		_last = event->pos();
		if (_drag == kDragPanel) {
			_panel->move(_panel->pos() + delta);
			refresh();
		} else if (_drag >= 0) {
			auto &cube = _cubes[_drag];
			const auto move = bounded(cube.center + delta) - cube.center;
			cube.angles += QPointF(-delta.y(), delta.x()) * .5;
			const auto dt = std::max<qint64>(1, _dragTime.restart());
			_throwSpeed = move * (double(kInterval) / dt);
			_throwSpeed /= std::max(1., _throwSpeed.manhattanLength() / (_radius * .45));
			// Sweep long pointer moves in small steps and propagate pushes through a stack.
			const auto steps = std::clamp(int(std::ceil(move.manhattanLength() / _radius)), 1, 64);
			cube.speed = _throwSpeed;
			auto pushed = false;
			for (auto i = 0; i != steps; ++i) {
				cube.center += move / steps;
				for (auto pass = 1; pass < _cubes.size() && resolveContacts(); ++pass) {
					pushed = true;
				}
			}
			// A held cube stays still between mouse events.
			cube.speed = {};
			if (pushed && !_timer.isActive()) {
				wake();
			}
			redraw();
		}
	}

	void mouseReleaseEvent(QMouseEvent *event) override {
		if (event->button() == Qt::LeftButton) {
			if (_drag >= 0) {
				auto &cube = _cubes[_drag];
				if (_motion->isChecked() && _dragTime.elapsed() <= 100) {
					cube.kick(_throwSpeed);
				}
				wake();
			}
			endDrag();
		}
	}

	void endDrag() {
		_drag = kNoDrag;
		unsetCursor();
	}

	QFrame *const _panel;
	QLabel *const _title;
	QCheckBox *const _motion;
	QPushButton *const _add;
	QPushButton *const _texture;
	QPushButton *const _reset;
	QTimer _timer{ this };
	QElapsedTimer _dragTime;
	QList<Cube> _cubes;
	QJsonObject _settings;
	Save _save;
	QImage _image;
	QPoint _last;
	QPointF _throwSpeed;
	int _ticksLeft = 0;
	int _radius = 1;
	int _drag = kNoDrag;
};

QPointer<Scene> scene;

} // namespace

void Show(QWidget *parent, bool reducedMotion, const QJsonObject &settings, Save save) {
	if (!parent) {
		parent = QApplication::activeWindow();
	}
	if (!parent) {
		return;
	}
	if (scene && scene->parentWidget() != parent) {
		Close();
	}
	if (!scene) {
		scene = new Scene(parent);
	}
	scene->open(reducedMotion, settings, std::move(save));
}

void Close() {
	delete scene.data();
}

} // namespace Plugins::Cubes
