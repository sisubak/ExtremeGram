#include "plugins/components/type_flow.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtCore/QTextBoundaryFinder>
#include <QtCore/QTimer>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QStaticText>
#include <QtWidgets/QApplication>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QTextEdit>
#include <algorithm>
#include <cmath>

namespace Plugins::Flow {
namespace {

constexpr auto kGlyphLimit = 12;
constexpr auto kParticleLimit = 36;
constexpr auto kEditLimit = 32;
constexpr auto kParticleMs = 420;
constexpr auto kDeleteMs = 240;
constexpr auto kCursorMs = 180;
constexpr auto kFrameMs = 16;

struct Options {
	bool active = false;
	bool typing = true;
	bool particles = false;
	bool erase = true;
	bool cursor = true;
	bool trail = true;
	bool blink = true;
	int style = 1;
	int duration = 110;
	int deleteStyle = 0;
	int trigger = 1;
	int movement = 0;
	int particleColor = 0;
	int count = 3;
	int cursorStyle = 0;
	int cursorColor = 0;
	QStringList symbols;
	QString hint;
	QColor color;

	[[nodiscard]] bool emits(bool deleting) const {
		return particles && trigger != (deleting ? 0 : 2);
	}
};

Options options;

template <typename Container, typename Predicate>
void RemoveIf(Container &items, Predicate remove) {
	items.erase(std::remove_if(items.begin(), items.end(), remove), items.end());
}

[[nodiscard]] QStringList CustomSymbols(const QString &symbols) {
	if (symbols.isEmpty()) {
		return { QStringLiteral("✦"), QStringLiteral("★"),
			QStringLiteral("❄"), QStringLiteral("♥") };
	}
	auto result = QStringList();
	if (symbols.contains(QChar(u' '))) {
		result = symbols.split(QChar(u' '), Qt::SkipEmptyParts);
		RemoveIf(result, [](const auto &token) { return token.size() > 16; });
		if (!result.isEmpty()) {
			return result;
		}
	}
	auto finder = QTextBoundaryFinder(QTextBoundaryFinder::Grapheme, symbols);
	for (auto i = 0; i < symbols.size();) {
		const auto next = finder.toNextBoundary();
		if (next <= i) {
			break;
		}
		if (!symbols.at(i).isSpace()) {
			result.push_back(symbols.mid(i, next - i));
		}
		i = next;
	}
	return result;
}

[[nodiscard]] QColor EffectColor(const QPalette &palette, int mode, int step) {
	constexpr QRgb rainbow[] = {
		0x64B5F6, 0xBA68C8, 0xF06292, 0xFFB74D,
		0x4DD0E1, 0x81C784, 0xE57373, 0xFFD54F,
	};
	constexpr QRgb fixed[] = {
		0x00E5FF, 0xB388FF, 0xFF4081, 0x00E676,
		0xFFD740, 0xFF6E40, 0xFFFFFF,
	};
	if (mode == 1) {
		return palette.text().color();
	} else if (mode == 2) {
		return QColor::fromRgb(rainbow[step % std::size(rainbow)]);
	} else if (mode >= 3 && mode < 10) {
		return QColor::fromRgb(fixed[mode - 3]);
	} else if (mode == 10 && options.color.isValid()) {
		return options.color;
	}
	return palette.highlight().color();
}

struct Span {
	QString text;
	QRect bounds;
};

struct Glyph {
	Span span;
	qint64 start;
	bool erase;
	int style;
	double drift;

	[[nodiscard]] int duration() const {
		return erase ? kDeleteMs : options.duration;
	}

	void paint(QPainter &p, qint64 now) const {
		const auto t = (now - start) / double(duration());
		if (t >= 1.) {
			return;
		}
		p.save();
		const auto center = span.bounds.center();
		p.translate(center);
		p.setOpacity((1. - t * t) * .9);
		const auto h = span.bounds.height();
		if (erase) {
			switch (style) {
			case 0:
				p.translate(h * drift * t, h * t * (1.9 * t - 1.));
				p.rotate(drift * 100. * t);
				break;
			case 1: p.translate(h * drift * .25 * t, h * t * t); break;
			case 2:
				p.translate(0., -h * .9 * t);
				p.scale(1. + .4 * t, 1. + .4 * t);
				break;
			case 3: p.scale(1. - t, 1. - t); break;
			case 4: p.translate(h * drift * t, -h * 4. * t * (1. - t)); break;
			case 5: p.translate(-h * (2. - t) * t, 0.); break;
			}
		} else {
			const auto f = (1. - t) * (1. - t);
			const auto offset = h * .5 * f;
			switch (style) {
			case 1: p.translate(0., -offset); break;
			case 2: p.translate(0., offset); break;
			case 3: {
				const auto scale = 1. + (.85 - 2.2 * (1. - t)) * f;
				p.scale(std::max(.12, scale), std::max(.12, scale));
			} break;
			case 4: p.translate(offset, 0.); break;
			case 5: p.translate(-offset, 0.); break;
			case 6: p.scale(1. + .8 * f, 1. + .8 * f); break;
			case 7: p.scale(1. - f, 1.); break;
			case 8: p.rotate(-140. * f); break;
			case 9:
				p.translate(0., -.5 * h);
				p.rotate(45. * (1. - 2.7 * t) * f);
				p.translate(0., .5 * h);
				break;
			case 10: p.scale(1. + .6 * f, 1. - .35 * f); break;
			}
		}
		p.drawText(span.bounds.translated(-center), Qt::AlignCenter, span.text);
		p.restore();
	}
};

struct Particle {
	QStaticText symbol;
	QPointF origin;
	QPointF velocity;
	double gravity;
	QColor color;
	qint64 start;
};

class Overlay;
QList<QPointer<Overlay>> overlays;

class Overlay final : public QWidget {
public:
	Overlay(QTextEdit *editor, std::function<bool()> reduced, std::function<void()> changed)
	: QWidget(editor->viewport())
	, _editor(editor)
	, _reduced(std::move(reduced))
	, _changed(std::move(changed)) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setFocusPolicy(Qt::NoFocus);
		hide();
		_clock.start();
		_timer.setTimerType(Qt::PreciseTimer);
		connect(&_timer, &QTimer::timeout, this, [this] { tick(); });
		editor->installEventFilter(this);
		editor->viewport()->installEventFilter(this);
		for (const auto bar : { editor->horizontalScrollBar(), editor->verticalScrollBar() }) {
			connect(bar, &QScrollBar::valueChanged, this, [this] {
				if (!isHidden()) {
					reset();
				}
			});
		}
		connect(editor, &QTextEdit::cursorPositionChanged, this, [this] {
			if (options.active && options.cursor && allowed()) {
				moveCursor();
			}
		});
		connect(editor, &QTextEdit::selectionChanged, this, [this] {
			if (_savedWidth >= 0 && _editor->textCursor().hasSelection()) {
				reset();
			}
		});
		connect(editor->document(), &QTextDocument::contentsChange, this,
			[this](int position, int removed, int added) {
				if (!_armed || !options.active || !allowed()) {
					return;
				}
				_armed = false;
				// IME commits can include the trailing document separator in both counts.
				if (removed && added
					&& position + added == _editor->document()->characterCount()) {
					--added;
					--removed;
				}
				const auto erase = !added;
				if (added > kEditLimit || removed > kEditLimit || (!removed && !added)
					|| (!(erase ? options.erase : options.typing) && !options.emits(erase))) {
					return;
				}
				// The layout reflects an insertion only after contentsChange returns.
				const auto generation = _generation;
				const auto revision = _editor->document()->revision();
				QTimer::singleShot(0, this, [this, position, added, erase, generation,
						revision, deleted = _deleted] {
					if (_generation != generation || !options.active || !allowed()
						|| revision != _editor->document()->revision()) {
						return;
					}
					animate(erase ? deleted : spans(position, position + added), erase);
				});
			});
	}

	void refresh() {
		reset();
		if (_changed) {
			_changed();
		}
	}

private:
	[[nodiscard]] bool allowed() const {
		return _editor->hasFocus() && !_editor->isReadOnly() && !_reduced();
	}

	void reset() {
		++_generation;
		_timer.stop();
		_glyphs.clear();
		_particles.clear();
		_cursor = _damage = {};
		_armed = false;
		_deleted.clear();
		if (_savedWidth >= 0) {
			_editor->setCursorWidth(_savedWidth);
			_savedWidth = -1;
		}
		hide();
	}

	[[nodiscard]] QList<Span> spans(int start, int end) const {
		auto result = QList<Span>();
		if (start < 0 || end <= start || end - start > kEditLimit
			|| end >= _editor->document()->characterCount()) {
			return result;
		}
		auto cursor = QTextCursor(_editor->document());
		cursor.setPosition(end);
		cursor.setPosition(start, QTextCursor::KeepAnchor);
		const auto text = cursor.selectedText();
		if (text.contains(QChar::ObjectReplacementCharacter)
			|| text.contains(QChar::ParagraphSeparator)) {
			return result;
		}
		// A joined emoji or a combining mark must stay with its base character.
		auto finder = QTextBoundaryFinder(QTextBoundaryFinder::Grapheme, text);
		auto left = _editor->cursorRect(cursor);
		for (auto i = 0; i < text.size() && result.size() < kGlyphLimit;) {
			const auto next = finder.toNextBoundary();
			if (next <= i) {
				break;
			}
			cursor.setPosition(start + next);
			const auto right = _editor->cursorRect(cursor);
			if (left.y() == right.y() && !text.at(i).isSpace()) {
				result.push_back({ text.mid(i, next - i), left.united(right) });
			}
			left = right;
			i = next;
		}
		return result;
	}

	bool eventFilter(QObject *watched, QEvent *event) override {
		if (!options.active) {
			return false;
		}
		const auto type = event->type();
		if (type == QEvent::Hide || type == QEvent::FocusOut || type == QEvent::Wheel
			|| type == QEvent::FontChange || type == QEvent::ReadOnlyChange) {
			reset();
		} else if (type == QEvent::Resize && watched == _editor->viewport() && !isHidden()) {
			// Word wrapping can displace the caret without a position change signal.
			reset();
		} else if (watched == _editor
			&& (type == QEvent::KeyPress || type == QEvent::InputMethod)) {
			if (!allowed()) {
				reset();
				return false;
			}
			_armed = false;
			_deleted.clear();
			auto cursor = _editor->textCursor();
			if (options.cursor && _cursor.isEmpty()) {
				_cursor = _editor->cursorRect(cursor);
			}
			if (type == QEvent::KeyPress) {
				const auto key = static_cast<QKeyEvent*>(event);
				if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
					reset();
					return false;
				}
				if (key->key() == Qt::Key_Backspace || key->key() == Qt::Key_Delete) {
					if (!options.erase && !options.emits(true)) {
						return false;
					}
					if (!cursor.hasSelection()) {
						cursor.movePosition(key->key() == Qt::Key_Backspace
							? QTextCursor::PreviousCharacter : QTextCursor::NextCharacter,
							QTextCursor::KeepAnchor);
					}
					_deleted = spans(cursor.selectionStart(), cursor.selectionEnd());
				} else if (key->text().isEmpty()
					|| key->modifiers().testFlag(Qt::ControlModifier)) {
					return false;
				}
			} else if (static_cast<QInputMethodEvent*>(event)->commitString().isEmpty()) {
				reset();
				return false;
			}
			_armed = true;
			QTimer::singleShot(0, this, [this] { _armed = false; _deleted.clear(); });
		}
		return false;
	}

	void addParticles(const Span &span, qint64 now) {
		const auto random = QRandomGenerator::global();
		const auto h = span.bounds.height();
		for (auto i = 0; i != options.count; ++i) {
			const auto symbol = options.symbols.isEmpty()
				? span.text
				: options.symbols.at(random->bounded(int(options.symbols.size())));
			auto text = QStaticText(symbol);
			text.setTextFormat(Qt::PlainText);
			text.prepare(QTransform(), _particleFont);
			const auto origin = QPointF(span.bounds.center())
				- QPointF(text.size().width(), text.size().height()) / 2.;
			const auto drift = random->generateDouble() * 2. - 1.;
			auto velocity = QPointF();
			auto gravity = 0.;
			switch (options.movement) {
			case 0: {
				const auto angle = 6.2831853 * i / options.count + drift;
				velocity = QPointF(std::cos(angle) * 1.35, std::sin(angle) - .35);
			} break;
			case 1:
				velocity = QPointF(drift, -3.4);
				gravity = 3.;
				break;
			case 2:
				velocity = QPointF(drift * .7, .75);
				gravity = .4;
				break;
			case 3: velocity = QPointF(drift * .55, -1.2 - .2 * drift); break;
			}
			if (_particles.size() >= kParticleLimit) {
				_particles.removeFirst();
			}
			const auto color = EffectColor(
				_editor->palette(), options.particleColor, random->bounded(8));
			_particles.push_back({ text, origin, velocity * h, gravity * h, color, now });
			_damage |= QRectF(origin, text.size()).toAlignedRect()
				.marginsAdded(QMargins(2, 2, 2, 2) * h);
		}
	}

	void animate(const QList<Span> &spans, bool erase) {
		if (spans.isEmpty()) {
			return;
		}
		const auto now = _clock.elapsed();
		const auto random = QRandomGenerator::global();
		_font = _editor->currentFont();
		_particleFont = _font;
		_particleFont.setPixelSize(std::max(8, spans.front().bounds.height() / 2));
		const auto origins = erase ? 4 : 3;
		for (auto i = 0; i != spans.size(); ++i) {
			const auto &span = spans[i];
			if (erase ? options.erase : options.typing) {
				if (_glyphs.size() >= kGlyphLimit) {
					_glyphs.removeFirst();
				}
				const auto style = erase ? options.deleteStyle
					: (options.style == 11) ? random->bounded(11) : options.style;
				const auto drift = random->generateDouble() * 2. - 1.;
				_glyphs.push_back({ span, now, erase, style, drift });
				_damage |= span.bounds.marginsAdded(
					QMargins(2, 2, 2, 2) * span.bounds.height());
			}
			if (options.emits(erase) && i < origins) {
				addParticles(span, now);
			}
		}
		start();
	}

	void moveCursor() {
		if (_editor->textCursor().hasSelection()) {
			reset();
			return;
		}
		auto next = _editor->cursorRect();
		next.setWidth(std::max(1, next.width()));
		if (_cursor.isEmpty() || next.y() != _cursor.y()) {
			_cursor = next;
		}
		if (_savedWidth < 0) {
			_savedWidth = _editor->cursorWidth();
			_editor->setCursorWidth(0);
		}
		_from = _cursor.topLeft();
		_cursor = next;
		_moved = _clock.elapsed();
		_color = EffectColor(_editor->palette(), options.cursorColor, _step++ % 8);
		_bright = true;
		_damage |= cursorArea().united(cursorArea().translated(_from - _cursor.topLeft()));
		start();
	}

	[[nodiscard]] QRect cursorArea() const {
		const auto h = _cursor.height();
		return _cursor.adjusted(-h, -2, h, 2);
	}

	void paintCursor(QPainter &p, qint64 now) const {
		const auto t = std::min(1., (now - _moved) / double(kCursorMs));
		const auto delta = QPointF(_from - _cursor.topLeft());
		const auto h = double(_cursor.height());
		const auto w = std::max(2., h * .12);
		const auto length = h * .52;
		p.setPen(Qt::NoPen);
		p.setBrush(_color);
		for (auto i = (options.trail && t < 1.) ? 3 : 0; i >= 0; --i) {
			const auto f = (1. - t) * (1. - t * (1. - .25 * i));
			p.save();
			p.translate(QPointF(_cursor.topLeft()) + delta * f);
			p.setOpacity((i ? (1. - t) / (1. + i) : 1.) * (_bright ? 1. : .12));
			switch (options.cursorStyle) {
			case 0: p.drawRoundedRect(QRectF(-w, h - w, length, w), w / 2., w / 2.); break;
			case 1: p.drawRoundedRect(QRectF(-w / 2., 0., w, h), w / 2., w / 2.); break;
			case 2: p.drawRect(QRectF(0., 0., 1., h)); break;
			case 3: p.drawRect(QRectF(-w, 0., 2. * w, h)); break;
			case 4:
				p.setOpacity(p.opacity() * .38);
				p.drawRect(QRectF(0., 0., length, h));
				break;
			case 5:
				p.setBrush(Qt::NoBrush);
				p.setPen(QPen(_color, 1.));
				p.drawRect(QRectF(0., .5, length, h - 1.));
				break;
			case 6: p.drawEllipse(QPointF(0., h - w), w, w); break;
			case 7:
				p.translate(0., h - w * 1.5);
				p.rotate(45.);
				p.drawRect(QRectF(-w, -w, 2. * w, 2. * w));
				break;
			case 8:
				p.setPen(QPen(_color, w, Qt::SolidLine, Qt::RoundCap));
				p.drawLine(QLineF(2. * w, w, -w, h - w));
				break;
			case 9: p.drawRoundedRect(QRectF(-w, 0., length, w), w / 2., w / 2.); break;
			}
			p.restore();
		}
	}

	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing);
		const auto now = _clock.elapsed();
		p.setPen(_editor->palette().highlight().color());
		p.setFont(_font);
		for (const auto &glyph : _glyphs) {
			glyph.paint(p, now);
		}
		p.setFont(_particleFont);
		for (const auto &particle : _particles) {
			const auto t = std::min(1., (now - particle.start) / double(kParticleMs));
			p.setOpacity(1. - t * t);
			p.setPen(particle.color);
			p.drawStaticText(particle.origin + particle.velocity * t
				+ QPointF(0., particle.gravity * t * t), particle.symbol);
		}
		if (_savedWidth >= 0) {
			paintCursor(p, now);
		}
	}

	void start() {
		if (isHidden()) {
			setGeometry(_editor->viewport()->rect());
			show();
			raise();
		}
		if (!_timer.isActive() || _timer.interval() != kFrameMs) {
			_timer.start(kFrameMs);
		}
		update(_damage);
	}

	void tick() {
		if (!options.active || !allowed()) {
			reset();
			return;
		}
		const auto now = _clock.elapsed();
		RemoveIf(_glyphs, [&](const Glyph &glyph) {
			return now - glyph.start >= glyph.duration();
		});
		while (!_particles.isEmpty() && now - _particles.front().start >= kParticleMs) {
			_particles.removeFirst();
		}
		if (_glyphs.isEmpty() && _particles.isEmpty()) {
			if (_savedWidth < 0) {
				reset();
				return;
			}
			if (now - _moved >= kCursorMs) {
				// A stationary cursor needs at most one repaint per blink.
				const auto blink = QApplication::cursorFlashTime() / 2;
				if (options.blink && blink > 0) {
					if (_timer.interval() != kFrameMs) {
						_bright = !_bright;
					}
					_timer.start(std::max(blink, 150));
				} else {
					_timer.stop();
				}
				update(_damage);
				_damage = cursorArea();
				return;
			}
		}
		update(_damage);
	}

	QTextEdit *const _editor;
	std::function<bool()> _reduced;
	std::function<void()> _changed;
	QTimer _timer{ this };
	QElapsedTimer _clock;
	QList<Glyph> _glyphs;
	QList<Particle> _particles;
	QList<Span> _deleted;
	QFont _font, _particleFont;
	QRect _cursor, _damage;
	QPoint _from;
	QColor _color;
	qint64 _moved = 0;
	quint64 _generation = 0;
	unsigned _step = 0;
	int _savedWidth = -1;
	bool _armed = false;
	bool _bright = true;
};

} // namespace

QJsonObject RandomStyles(const QJsonObject &current, StyleMix mix) {
	auto changes = QJsonObject();
	const auto pick = [&](const char *key, int count) {
		const auto name = QString::fromLatin1(key);
		const auto previous = current.value(name).toInt(-1);
		const auto skip = (previous >= 0 && previous < count);
		const auto next = QRandomGenerator::global()->bounded(count - int(skip));
		changes.insert(name, next + int(skip && next >= previous));
	};
	// A mix picks concrete, built-in styles. Leave manual symbols, HEX, the
	// per-letter random mode and the rest of the user's preferences out of it.
	if (mix == StyleMix::All) {
		pick("type_style", 11);
		pick("delete_style", 6);
	}
	if (mix == StyleMix::All || mix == StyleMix::Particles) {
		pick("particle_type", 8);
		pick("particle_move", 4);
		pick("particle_color", 3);
	}
	if (mix == StyleMix::All || mix == StyleMix::Cursor) {
		pick("cursor_style", 10);
		pick("cursor_color", 10);
	}
	return changes;
}

void by_utf8xbot_82401(QTextEdit *editor, std::function<bool()> reduced,
		std::function<void()> changed) {
	RemoveIf(overlays, [](const auto &overlay) { return overlay.isNull(); });
	for (const auto &overlay : overlays) {
		if (overlay->parentWidget() == editor->viewport()) {
			return;
		}
	}
	overlays.push_back(new Overlay(editor, std::move(reduced), std::move(changed)));
}

QStringList HintPresets() {
	return {
		QStringLiteral("Свой текст"), QStringLiteral("Напиши что-нибудь ✨"),
		QStringLiteral("Мысли вслух..."), QStringLiteral("Твори магию ✦"),
		QStringLiteral("Секретное послание 🔒"), QStringLiteral("Передать сигнал 📡"),
		QStringLiteral("Печатай красиво..."), QStringLiteral("Скрыть подсказку"),
	};
}

void by_utf8xbot_82402(QJsonObject profile, QJsonObject settings) {
	const auto option = [&](const char *key, int fallback, int maximum) {
		const auto value = settings.value(QString::fromLatin1(key)).toInt(fallback);
		return std::clamp(value, 0, maximum);
	};
	options.active = !profile.isEmpty();
	options.typing = settings.value(QStringLiteral("type_enabled")).toBool(true);
	options.style = option("type_style", 1, 11);
	const auto speed = option("type_speed", 3, 6);
	const auto durations = profile.value(QStringLiteral("durations")).toArray();
	options.duration = durations.size() == 7
		? std::clamp(durations.at(speed).toInt(110), 40, 350)
		: 110;
	options.erase = settings.value(QStringLiteral("delete_enabled")).toBool(true);
	options.deleteStyle = option("delete_style", 0, 5);
	options.particles = settings.value(QStringLiteral("particles_enabled")).toBool();
	options.trigger = option("particle_trigger", 1, 2);
	options.movement = option("particle_move", 0, 3);
	options.particleColor = option("particle_color", 0, 2);
	options.count = std::max(1, option("particle_count", 3, 5));
	const auto symbols = settings.value(QStringLiteral("particle_custom_symbols"))
		.toString().left(80).simplified();
	const auto type = option("particle_type", symbols.isEmpty() ? 2 : 8, 8);
	const auto pools = QStringList{
		QString(), QStringLiteral("❄ ❅ ❆ ✻ ·"), QStringLiteral("✦ ✧ ★ ⋆ ✵"),
		QStringLiteral("♥ ♡ ❥ ❤"), QStringLiteral("• ◦ ∘ ● ◌"), QStringLiteral("◆ ◇ ▲ △ ●"),
		QStringLiteral("0 1 { } / #"), QStringLiteral("♪ ♫ ♬ ♩"),
	};
	options.symbols = (type == 8)
		? CustomSymbols(symbols)
		: pools[type].split(QChar(u' '), Qt::SkipEmptyParts);
	options.cursor = settings.value(QStringLiteral("cursor_enabled")).toBool(true);
	options.trail = settings.value(QStringLiteral("cursor_trail")).toBool(true);
	options.blink = settings.value(QStringLiteral("cursor_blink")).toBool(true);
	options.cursorStyle = option("cursor_style", 0, 9);
	options.color = QColor(settings.value(QStringLiteral("cursor_custom_hex")).toString());
	options.cursorColor = option("cursor_color", options.color.isValid() ? 10 : 0, 10);
	const auto hint = settings.value(QStringLiteral("hint_custom_text"))
		.toString().left(80).simplified();
	const auto preset = option("hint_preset", hint.isEmpty() ? 1 : 0, 7);
	options.hint = !settings.value(QStringLiteral("hint_enabled")).toBool(!hint.isEmpty())
		? QString()
		: !preset ? hint
		: (preset == 7) ? QStringLiteral(" ") : HintPresets().at(preset);
	const auto copy = overlays;
	for (const auto &overlay : copy) {
		if (overlay) overlay->refresh();
	}
}

QString by_utf8xbot_82403() {
	return options.active ? options.hint : QString();
}

} // namespace Plugins::Flow
