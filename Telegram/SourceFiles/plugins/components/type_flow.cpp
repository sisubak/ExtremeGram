#include "plugins/components/type_flow.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtCore/QTimer>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QTextEdit>
#include <algorithm>
#include <cmath>

namespace Plugins::Flow {
namespace {

struct Options {
	bool active = false;
	bool typing = true;
	bool particles = false;
	bool erase = true;
	bool cursor = true;
	bool trail = true;
	int style = 1;
	int duration = 110;
	int count = 3;
	QString symbols;
	QString hint;
	QColor color;
};

Options options;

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
		_timer.setInterval(16);
		connect(&_timer, &QTimer::timeout, this, [this] {
			const auto now = _clock.elapsed();
			while (!_glyphs.isEmpty() && now - _glyphs.first().start > 440) _glyphs.removeFirst();
			if (!options.active || !_editor->hasFocus() || _reduced()
				|| (_glyphs.isEmpty() && now - _moved >= 180)) {
				by_utf8xbot_82405();
			} else {
				update();
			}
		});
		editor->installEventFilter(this);
		editor->viewport()->installEventFilter(this);
		connect(editor, &QTextEdit::cursorPositionChanged, this, [this] {
			if (!options.active || !options.cursor || !_editor->hasFocus() || _reduced()) return;
			const auto next = _editor->cursorRect();
			if (_cursor.isEmpty() || _editor->textCursor().hasSelection()) {
				_cursor = next;
				return;
			}
			_origin = _cursor;
			_cursor = next;
			_moved = _clock.elapsed();
			by_utf8xbot_82404();
		});
		connect(editor->document(), &QTextDocument::contentsChange, this,
			[this](int position, int removed, int added) {
				if (!_armed || !options.active || _reduced() || !_editor->hasFocus()) return;
				_armed = false;
				if (added < 0 || added > 32 || removed > 32 || (!removed && !added)) return;
				const auto erase = (added == 0);
				if (erase && !options.erase && !options.particles) return;
				if (!erase && !options.typing && !options.particles) return;
				const auto generation = _generation;
				const auto revision = _editor->document()->revision();
				QTimer::singleShot(0, this, [this, position, added, erase, generation,
						revision, before = _before, deleted = _deleted] {
					if (_generation != generation || !options.active || _reduced()
						|| !_editor->hasFocus() || revision != _editor->document()->revision()) return;
					const auto end = position + added;
					if (position < 0 || end >= _editor->document()->characterCount()) return;
					auto bounds = before;
					auto text = deleted;
					if (!erase) {
						auto cursor = QTextCursor(_editor->document());
						cursor.setPosition(end);
						const auto edge = _editor->cursorRect(cursor);
						cursor.setPosition(position, QTextCursor::KeepAnchor);
						text = cursor.selectedText();
						bounds = _editor->cursorRect(cursor);
						if (bounds.y() != edge.y()) return;
						bounds = bounds.united(edge);
					}
					if (text.isEmpty() || text.contains(QChar::ObjectReplacementCharacter)
						|| text.contains(QChar::ParagraphSeparator)) return;
					if (_glyphs.size() >= 12) _glyphs.removeFirst();
					_glyphs.push_back({ text, bounds, _clock.elapsed(), erase,
						options.style == 11 ? QRandomGenerator::global()->bounded(11) : options.style });
					by_utf8xbot_82404();
				});
			});
	}

	void by_utf8xbot_82405() {
		++_generation;
		_timer.stop();
		_glyphs.clear();
		_cursor = {};
		_origin = {};
		_armed = false;
		_deleted.clear();
		hide();
	}

	void by_utf8xbot_82406() {
		by_utf8xbot_82405();
		if (_changed) _changed();
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (!options.active) return false;
		if (event->type() == QEvent::Hide || event->type() == QEvent::FocusOut
			|| event->type() == QEvent::Wheel) {
			by_utf8xbot_82405();
		} else if (watched == _editor && (event->type() == QEvent::KeyPress
			|| event->type() == QEvent::InputMethod) && !_reduced()) {
			auto cursor = _editor->textCursor();
			_before = _editor->cursorRect(cursor);
			if (_cursor.isEmpty()) _cursor = _before;
			_deleted.clear();
			_armed = false;
			if (event->type() == QEvent::KeyPress) {
				const auto key = static_cast<QKeyEvent*>(event);
				if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
					by_utf8xbot_82405();
					return false;
				}
				if (key->key() == Qt::Key_Backspace || key->key() == Qt::Key_Delete) {
					if (!cursor.hasSelection()) {
						cursor.movePosition(key->key() == Qt::Key_Backspace
							? QTextCursor::PreviousCharacter : QTextCursor::NextCharacter,
							QTextCursor::KeepAnchor);
					}
					if (cursor.selectionEnd() - cursor.selectionStart() > 32) return false;
					_deleted = cursor.selectedText();
					_before = _before.united(_editor->cursorRect(cursor));
				} else if (key->text().isEmpty() || key->modifiers().testFlag(Qt::ControlModifier)) {
					return false;
				}
			} else if (static_cast<QInputMethodEvent*>(event)->commitString().isEmpty()) {
				return false;
			}
			_armed = true;
			QTimer::singleShot(0, this, [this] { _armed = false; _deleted.clear(); });
		}
		return false;
	}

	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing);
		const auto now = _clock.elapsed();
		const auto color = options.color.isValid() ? options.color : _editor->palette().highlight().color();
		p.setPen(color);
		p.setFont(_editor->currentFont());
		for (const auto &glyph : _glyphs) {
			const auto elapsed = now - glyph.start;
			const auto t = std::min(1., double(elapsed) / (glyph.erase ? 200 : options.duration));
			const auto fraction = glyph.erase ? t : std::pow(1. - t, 2.);
			const auto center = glyph.bounds.center();
			if (t < 1. && (glyph.erase ? options.erase : options.typing)) {
				p.save();
				p.translate(center);
				p.setOpacity((1. - t * t) * .9);
				const auto style = glyph.erase ? 2 : glyph.style;
				const auto h = glyph.bounds.height() * .42 * fraction;
				if (style == 1 || style == 2) p.translate(0., style == 1 ? -h : h);
				if (style == 4 || style == 5) p.translate(style == 4 ? h : -h, 0.);
				if (style == 3 || style == 6) {
					const auto scale = 1. + (style == 3 ? -.6 : .6) * fraction;
					p.scale(scale, scale);
				}
				if (style == 7) p.scale(1. - fraction, 1.);
				if (style == 8 || style == 9) p.rotate((style == 8 ? -100. : 32.) * fraction);
				if (style == 10) p.scale(1. + .6 * fraction, 1. - .35 * fraction);
				p.drawText(glyph.bounds.translated(-center), Qt::AlignCenter, glyph.text);
				p.restore();
			}
			if (options.particles) {
				const auto phase = std::min(1., elapsed / 420.);
				p.save();
				p.setOpacity(1. - phase);
				auto font = p.font();
				font.setPixelSize(std::max(8, glyph.bounds.height() / 2));
				p.setFont(font);
				for (auto i = 0; i < options.count; ++i) {
					const auto angle = 6.2831853 * i / options.count + .4;
					const auto delta = QPointF(std::cos(angle) * 21., std::sin(angle) * 13. - 6.);
					p.drawText(QPointF(center) + delta * phase, options.symbols.section(
						QChar(u' '), i % (options.symbols.count(QChar(u' ')) + 1),
						i % (options.symbols.count(QChar(u' ')) + 1)));
				}
				p.restore();
			}
		}
		if (options.cursor && !_origin.isEmpty()) {
			const auto t = std::min(1., (now - _moved) / 180.);
			const auto delta = QPointF(_origin.bottomLeft() - _cursor.bottomLeft());
			for (auto i = options.trail ? 3 : 0; i >= 0; --i) {
				const auto lag = std::pow(1. - t, 3. - .5 * i);
				const auto point = QPointF(_cursor.bottomLeft()) + delta * lag;
				p.setOpacity((1. - t * t) / (1. + i));
				p.fillRect(QRectF(point.x() - 3., point.y() - 2., 8., 2.), color);
			}
		}
	}

private:
	void by_utf8xbot_82404() {
		setGeometry(_editor->viewport()->rect());
		if (isHidden()) { show(); raise(); }
		if (!_timer.isActive()) _timer.start();
		update();
	}

	struct Glyph {
		QString text;
		QRect bounds;
		qint64 start;
		bool erase;
		int style;
	};
	QTextEdit *const _editor;
	std::function<bool()> _reduced;
	std::function<void()> _changed;
	QTimer _timer;
	QElapsedTimer _clock;
	QList<Glyph> _glyphs;
	QRect _cursor, _origin, _before;
	QString _deleted;
	qint64 _moved = 0;
	quint64 _generation = 0;
	bool _armed = false;
};

}

void by_utf8xbot_82401(QTextEdit *editor, std::function<bool()> reduced,
		std::function<void()> changed) {
	overlays.removeIf([](const auto &overlay) { return overlay.isNull(); });
	overlays.push_back(new Overlay(editor, std::move(reduced), std::move(changed)));
}

void by_utf8xbot_82402(QJsonObject profile, QJsonObject settings) {
	options.active = !profile.isEmpty();
	options.typing = settings.value(QStringLiteral("type_enabled")).toBool(true);
	options.style = std::clamp(settings.value(QStringLiteral("type_style")).toInt(1), 0, 11);
	const auto speed = std::clamp(settings.value(QStringLiteral("type_speed")).toInt(3), 0, 6);
	const auto durations = profile.value(QStringLiteral("durations")).toArray();
	options.duration = durations.size() == 7 ? std::clamp(durations.at(speed).toInt(110), 40, 350) : 110;
	options.particles = settings.value(QStringLiteral("particles_enabled")).toBool();
	options.symbols = settings.value(QStringLiteral("particle_custom_symbols")).toString().left(64).simplified();
	if (options.symbols.isEmpty()) options.symbols = QStringLiteral("✦ ★ •");
	options.count = std::clamp(settings.value(QStringLiteral("particle_count")).toInt(3), 1, 5);
	options.cursor = settings.value(QStringLiteral("cursor_enabled")).toBool(true);
	options.trail = settings.value(QStringLiteral("cursor_trail")).toBool(true);
	options.erase = settings.value(QStringLiteral("delete_enabled")).toBool(true);
	options.color = QColor(settings.value(QStringLiteral("cursor_custom_hex")).toString());
	options.hint = settings.value(QStringLiteral("hint_custom_text")).toString().simplified().left(80);
	const auto copy = overlays;
	for (const auto &overlay : copy) {
		if (overlay) overlay->by_utf8xbot_82406();
	}
}

QString by_utf8xbot_82403() {
	return options.active ? options.hint : QString();
}

}
