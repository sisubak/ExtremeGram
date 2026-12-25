#include "plugins/components/dancing_frog.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStyle>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>

namespace Plugins::DancingFrog {
namespace {

constexpr auto kLimit = 5;
constexpr int kSpeed[] = { 30, 60, 120, 240, 480 };
constexpr auto kTurn = 6.283185307179586;

QString Key(const char *name, int index = 0) {
	return QString::fromLatin1(name) + (index
		? QStringLiteral("_%1").arg(index + 1) : QString());
}

int Number(const QJsonObject &data, const QString &key, int value, int low, int high) {
	const auto field = data.value(key);
	auto ok = false;
	const auto parsed = field.toString().toInt(&ok);
	return std::clamp(ok ? parsed : field.toInt(value), low, high);
}

struct Options {
	Options() = default;
	Options(const QJsonObject &data, int index)
	: size(Number(data, Key("size_dp", index), 120, 40, 400))
	, alpha(Number(data, Key("alpha_percent", index), 100, 10, 100))
	, speed(Number(data, Key("walk_speed_preset", index), 2, 0, 4))
	, path(Number(data, Key("move_mode", index), 1, 0, 3)) {
	}
	int size = 120;
	int alpha = 100;
	int speed = 2;
	int path = 1;
};

double Bounce(double distance, double limit) {
	return limit > 0. ? limit - std::abs(std::fmod(distance, 2 * limit) - limit) : 0.;
}

QPoint Position(int mode, int index, double distance, double w, double h) {
	const auto offset = (index + 1) * .17;
	if (mode == 2 && w + h > 0.) {
		const auto perimeter = 2 * (w + h);
		const auto t = std::fmod(distance + offset * perimeter, perimeter);
		if (t < w) return { qRound(t), 0 };
		if (t < w + h) return { qRound(w), qRound(t - w) };
		if (t < 2 * w + h) return { qRound(2 * w + h - t), qRound(h) };
		return { 0, qRound(perimeter - t) };
	} else if (mode == 3) {
		const auto t = kTurn * offset + distance * 2 / std::max(1., w + h);
		return { qRound(w * (.5 + .5 * std::sin(t))), qRound(h * (.5 + .5 * std::sin(2 * t))) };
	}
	return { qRound(Bounce(distance + w * offset, w)), mode == 0
		? qRound(h * (1. - offset))
		: qRound(Bounce(distance * .65 + h * (1. - offset), h)) };
}

// Small, click-through children keep repaints local to the moving figures.
// All artwork is drawn here, without fetching a GIF or starting Android code.
class Frog final : public QWidget {
public:
	Frog(QWidget *parent, int index) : QWidget(parent), _index(index) {
		setObjectName(Key("dancing_frog", index));
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setFocusPolicy(Qt::NoFocus);
	}

	void configure(Options options, double scale) {
		_options = options;
		_scale = scale;
		const auto size = std::min({ qRound(_scale * options.size),
			parentWidget()->width(), parentWidget()->height() });
		resize(size, size);
		advance(0., false);
	}

	void advance(double dt, bool walking) {
		_phase = std::fmod(_phase + dt * 8., kTurn);
		if (walking) _distance += dt * kSpeed[_options.speed] * _scale;
		move(Position(_options.path, _index, _distance,
			parentWidget()->width() - width(), parentWidget()->height() - height()));
		update();
	}

private:
	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setOpacity(_options.alpha / 100.);
		p.scale(width() / 100., height() / 100.);
		const auto beat = std::sin(_phase + _index);
		const auto hop = 8. * beat * beat;
		const auto ink = QColor(21, 68, 55);
		const auto green = QColor(105, 218, 125);
		const auto oval = [&](QRectF rect, QColor fill, double stroke = 2.3) {
			p.setBrush(fill);
			p.setPen(stroke ? QPen(ink, stroke) : QPen(Qt::NoPen));
			p.drawEllipse(rect);
		};
		oval({ 20 + hop, 86, 60 - hop * 2, 7 }, QColor(14, 46, 40, 52), 0.);
		p.translate(50., 57. - hop);
		p.rotate(beat * 8.);
		for (const auto side : { -1, 1 }) {
			p.save();
			p.scale(side, 1);
			oval({ 10., 14., 21., 15. }, QColor(68, 174, 98));
			oval({ 10., 23. - std::max(0., side * beat * 6.), 25., 9. }, green);
			p.translate(14, 5);
			p.rotate(-32. - side * beat * 45.);
			oval({ -2., -6., 26., 12. }, green);
			p.restore();
		}
		oval({ -22., -10., 44., 40. }, green);
		oval({ -15., 4., 30., 22. }, QColor(241, 255, 185), 0.);
		for (const auto x : { -18., 18. }) oval({ x - 14, -36., 28., 29. }, green);
		oval({ -34., -27., 68., 36. }, green);
		for (const auto x : { -18., 18. }) {
			oval({ x - 10., -32., 20., 22. }, QColor(250, 255, 232), 0.);
			oval({ x - 6. + beat, -29., 13., 16. }, ink, 0.);
			oval({ x - 4. + beat, -27., 5., 5. }, Qt::white, 0.);
			oval({ x * 1.25 - 6., -9., 12., 6. }, QColor(255, 156, 141), 0.);
		}
		auto smile = QPainterPath(QPointF(-10., -7.));
		smile.quadTo(0., 4. + .5 * hop, 10., -7.);
		p.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap));
		p.setBrush(Qt::NoBrush);
		p.drawPath(smile);
	}

	const int _index;
	Options _options;
	double _scale = 1.;
	double _distance = 0.;
	double _phase = 0.;
};

class Session final : public QObject {
public:
	Session(QWidget *parent, int generation)
	: QObject(parent), window(parent), generation(generation) {
		window->installEventFilter(this);
		connect(&timer, &QTimer::timeout, this, [this] {
			const auto step = std::min<qint64>(elapsed.restart(), 100) / 1000.;
			for (const auto &frog : frogs) if (frog) frog->advance(step, walking);
		});
	}

	void refresh() {
		walking = settings.value(Key("walking_enabled")).toBool(true);
		const auto count = settings.value(Key("enabled")).toBool(true)
			? Number(settings, Key("frog_count"), 1, 0, kLimit) : 0;
		for (auto i = 0; i != kLimit; ++i) {
			auto &frog = frogs[i];
			if (i < count) {
				if (!frog) frog = new Frog(window, i);
				frog->configure(Options(settings, i), scale);
				frog->show();
			} else if (frog) {
				delete frog.data();
			}
		}
		syncTimer();
	}

	void syncTimer() {
		const auto animate = frogs.front() && window->isVisible() && !window->isMinimized()
			&& !settings.value(Key("reduced_motion")).toBool()
			&& window->style()->styleHint(QStyle::SH_Widget_Animate, nullptr, window);
		if (!animate) {
			timer.stop();
		} else if (!timer.isActive()) {
			elapsed.start();
			timer.start(33);
		}
	}

	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == window) {
			switch (event->type()) {
			case QEvent::Hide: timer.stop(); break;
			case QEvent::Resize: refresh(); break;
			case QEvent::WindowStateChange:
			case QEvent::StyleChange:
			case QEvent::Show: syncTimer(); break;
			default: break;
			}
		}
		return false;
	}

	QWidget *const window;
	const int generation;
	QJsonObject settings;
	Save save;
	double scale = 1.;
	QPointer<QDialog> dialog;
	std::array<QPointer<Frog>, kLimit> frogs;
	QTimer timer;
	QElapsedTimer elapsed;
	bool walking = true;
};

QPointer<Session> current;

struct Controls {
	QSpinBox *size;
	QSpinBox *opacity;
	QComboBox *path;
	QComboBox *speed;
};

QSpinBox *Spin(const QString &key, int min, int max, int value) {
	const auto result = new QSpinBox();
	result->setObjectName(key);
	result->setRange(min, max);
	result->setValue(value);
	return result;
}

void BuildSettings(Session *session, QDialog *dialog) {
	dialog->setWindowTitle(QStringLiteral("Dancing Frog"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	const auto layout = new QVBoxLayout(dialog);
	const auto original = session->settings;
	const auto count = Spin(Key("frog_count"), 0, kLimit, Number(original, Key("frog_count"), 1, 0, kLimit));
	const auto top = new QFormLayout();
	top->addRow(QStringLiteral("Количество лягушек"), count);
	layout->addLayout(top);
	const auto walking = new QCheckBox(QStringLiteral("Перемещаться по окну"));
	walking->setChecked(original.value(Key("walking_enabled")).toBool(true));
	layout->addWidget(walking);
	const auto motion = new QCheckBox(QStringLiteral("Отключить анимацию"));
	motion->setChecked(original.value(Key("reduced_motion")).toBool());
	layout->addWidget(motion);
	const auto tabs = new QTabWidget();
	layout->addWidget(tabs);
	auto controls = std::array<Controls, kLimit>();
	for (auto i = 0; i != kLimit; ++i) {
		const auto options = Options(original, i);
		const auto page = new QWidget();
		const auto form = new QFormLayout(page);
		auto &c = controls[i];
		c.size = Spin(Key("size_dp", i), 40, 400, options.size);
		c.opacity = Spin(Key("alpha_percent", i), 10, 100, options.alpha);
		c.opacity->setSuffix(QStringLiteral(" %"));
		c.path = new QComboBox();
		c.path->setObjectName(Key("move_mode", i));
		c.path->addItems({ QStringLiteral("По горизонтали"), QStringLiteral("По диагонали"),
			QStringLiteral("По краю"), QStringLiteral("Восьмёрка") });
		c.path->setCurrentIndex(options.path);
		c.speed = new QComboBox();
		c.speed->setObjectName(Key("walk_speed_preset", i));
		c.speed->addItems({ QStringLiteral("Очень медленно"), QStringLiteral("Медленно"),
			QStringLiteral("Обычно"), QStringLiteral("Быстро"), QStringLiteral("Очень быстро") });
		c.speed->setCurrentIndex(options.speed);
		form->addRow(QStringLiteral("Размер"), c.size);
		form->addRow(QStringLiteral("Непрозрачность"), c.opacity);
		form->addRow(QStringLiteral("Траектория"), c.path);
		form->addRow(QStringLiteral("Скорость"), c.speed);
		tabs->addTab(page, QString::number(i + 1));
	}
	const auto sync = [=] {
		for (auto i = 0; i != kLimit; ++i) {
			tabs->setTabEnabled(i, i < count->value());
			controls[i].path->setEnabled(walking->isChecked() && !motion->isChecked());
			controls[i].speed->setEnabled(walking->isChecked() && !motion->isChecked());
		}
		tabs->setEnabled(count->value() > 0);
		walking->setEnabled(!motion->isChecked() && count->value() > 0);
	};
	QObject::connect(count, qOverload<int>(&QSpinBox::valueChanged), dialog, sync);
	QObject::connect(walking, &QCheckBox::toggled, dialog, sync);
	QObject::connect(motion, &QCheckBox::toggled, dialog, sync);
	sync();
	const auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	QObject::connect(buttons, &QDialogButtonBox::accepted, session, [=] {
		if (session->dialog != dialog || session->settings != original) return;
		auto next = original;
		next.insert(Key("enabled"), true);
		next.insert(Key("frog_count"), QString::number(count->value()));
		next.insert(Key("walking_enabled"), walking->isChecked());
		next.insert(Key("reduced_motion"), motion->isChecked());
		for (auto i = 0; i < count->value(); ++i) {
			const auto &c = controls[i];
			next.insert(Key("size_dp", i), QString::number(c.size->value()));
			next.insert(Key("alpha_percent", i), QString::number(c.opacity->value()));
			next.insert(Key("move_mode", i), c.path->currentIndex());
			next.insert(Key("walk_speed_preset", i), c.speed->currentIndex());
		}
		const auto save = session->save;
		const auto guard = QPointer<Session>(session);
		if (save && !save(next)) return;
		if (!guard || session->dialog != dialog) return;
		session->settings = std::move(next);
		session->refresh();
		dialog->accept();
	});
	QObject::connect(dialog, &QDialog::finished, session, [=] {
		if (session->dialog == dialog) session->dialog.clear();
	});
}

} // namespace

void Attach(QWidget *parent, QJsonObject settings, Save save, int scalePercent, int generation) {
	if (current && (current->window != parent || current->generation != generation)) Close();
	if (!parent) return;
	const auto fresh = !current;
	if (fresh) current = new Session(parent, generation);
	current->save = std::move(save);
	const auto scale = std::clamp(scalePercent, 50, 400) / 100.;
	if (!fresh && current->scale == scale && current->settings == settings) return;
	if (current->dialog && current->settings != settings) current->dialog->reject();
	current->scale = scale;
	current->settings = std::move(settings);
	current->refresh();
}

void ShowSettings(QWidget *parent) {
	if (!current || current->window != parent) return;
	if (!current->dialog) {
		current->dialog = new QDialog(parent);
		BuildSettings(current, current->dialog);
	}
	current->dialog->show();
	current->dialog->raise();
	current->dialog->activateWindow();
}

void Close() {
	if (!current) return;
	const auto session = current.data();
	current.clear();
	const auto dialog = session->dialog;
	const auto frogs = session->frogs;
	delete session;
	if (dialog) dialog->reject();
	for (const auto &frog : frogs) delete frog.data();
}

} // namespace Plugins::DancingFrog
