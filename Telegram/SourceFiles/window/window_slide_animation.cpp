/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "window/window_slide_animation.h"

#include "core/enhanced_settings.h"
#include "custom/smooth_animations.h"
#include "custom/components/frost.h"
#include "custom/redesign.h"
#include <QtGui/QPainterPath>
#include <QtWidgets/QWidget>
#include "styles/style_basic.h"

#include <algorithm>
#include <cmath>

namespace Window {

void SlideAnimation::paintContents(QPainter &p) const {
	const auto retina = style::DevicePixelRatio();
	const auto smoothBlur = EnhancedSettings::Get(
		EnhancedSettings::Option::SmoothInterfaceAnimations)
		&& EnhancedSettings::Get(
			EnhancedSettings::Option::SmoothMotionBlur);

	const auto slideLeft = (_direction == SlideDirection::FromLeft);
	const auto progress = _animation.value(slideLeft ? 0. : 1.);
	const auto backdrop = Custom::by_utf8xbot_83614(dynamic_cast<QWidget*>(p.device()));
	if (Custom::Animations::by_utf8xbot_58742()) {
		p.save();
		if (backdrop) {
			p.setCompositionMode(QPainter::CompositionMode_Source);
		}
		p.drawPixmap(0, 0, _cacheUnder);
		p.setOpacity(p.opacity() * progress);
		p.drawPixmap(0, 0, _cacheOver);
		p.restore();
		return;
	}
	if (_spring) {
		const auto t = slideLeft ? 1. - progress : progress;
		const auto eased = Custom::Frost::by_utf8xbot_81202(1., t);
		const auto &incoming = slideLeft ? _cacheUnder : _cacheOver;
		const auto &outgoing = slideLeft ? _cacheOver : _cacheUnder;
		const auto size = incoming.deviceIndependentSize();
		const auto shift = (slideLeft ? -1. : 1.) * (1. - eased)
			* std::min(size.width() * .18, double(style::ConvertScale(112)));
		const auto inset = style::ConvertScale(12) * (1. - std::min(1., eased));
		p.save();
		if (backdrop) {
			p.setCompositionMode(QPainter::CompositionMode_Source);
		}
		p.drawPixmap(0, 0, outgoing);
		p.setOpacity(p.opacity() * std::clamp(t * 3.8, 0., 1.));
		p.translate(std::round(shift * retina) / retina, 0.);
		if (inset > 0.) {
			auto path = QPainterPath();
			const auto radius = 2. * inset;
			path.addRoundedRect(QRectF(QPointF(), size).adjusted(inset, inset, -inset, -inset),
				radius, radius);
			p.setClipPath(path, Qt::IntersectClip);
		}
		p.drawPixmap(0, 0, incoming);
		p.restore();
		return;
	}
	if (_withFade) {
		const auto dt = slideLeft
			? (1. - progress)
			: progress;
		const auto easeOut = anim::easeOutCirc(1., dt);
		const auto easeIn = anim::easeInCirc(1., dt);
		const auto arrivingAlpha = easeOut;
		const auto departingAlpha = 1. - easeIn;
		const auto leftWidthFull = _cacheUnder.width() / retina;
		const auto rightWidthFull = _cacheOver.width() / retina;
		const auto leftCoord = slideLeft
			? anim::interpolate(-leftWidthFull, 0, easeOut)
			: anim::interpolate(0, -leftWidthFull, easeIn);
		const auto leftAlpha = (slideLeft ? arrivingAlpha : departingAlpha);
		const auto rightCoord = slideLeft
			? anim::interpolate(0, rightWidthFull, easeIn)
			: anim::interpolate(rightWidthFull, 0, easeOut);
		const auto rightAlpha = (slideLeft ? departingAlpha : arrivingAlpha);

		const auto leftWidth = (leftWidthFull + leftCoord);
		const auto rightWidth = rightWidthFull - rightCoord;

		if (!_mask.isNull()) {
			auto frame = QImage(
				_mask.size(),
				QImage::Format_ARGB32_Premultiplied);
			frame.setDevicePixelRatio(_mask.devicePixelRatio());
			frame.fill(Qt::transparent);
			QPainter q(&frame);

			if (leftWidth > 0) {
				q.setOpacity(leftAlpha);
				q.drawPixmap(
					0,
					0,
					_cacheUnder,
					_cacheUnder.width()
						- leftWidth * style::DevicePixelRatio(),
					0,
					leftWidth * style::DevicePixelRatio(),
					_topSkip * retina);
			}

			if (rightWidth > 0) {
				q.setOpacity(rightAlpha);
				q.drawPixmap(
					rightCoord,
					0,
					_cacheOver,
					0,
					0,
					rightWidth * style::DevicePixelRatio(),
					_topSkip * retina);
			}

			q.setOpacity(1.);
			q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
			q.drawPixmap(0, 0, _mask);

			p.drawImage(0, 0, frame);
		}

		if (leftWidth > 0) {
			p.setOpacity(leftAlpha);
			p.drawPixmap(
				0,
				_topSkip,
				_cacheUnder,
				(_cacheUnder.width() - leftWidth * retina),
				_topSkip * retina,
				leftWidth * retina,
				_cacheUnder.height() - _topSkip * retina);
		}
		if (rightWidth > 0) {
			p.setOpacity(rightAlpha);
			p.drawPixmap(
				rightCoord,
				_topSkip,
				_cacheOver,
				0,
				_topSkip * retina,
				rightWidth * retina,
				_cacheOver.height() - _topSkip * retina);
		}
	} else if (_direction == SlideDirection::FromBottom) {
		const auto height = _cacheOver.height() / retina;
		const auto offset = anim::interpolate(0, height, progress);
		p.drawPixmap(
			QRect(QPoint(0, -offset), _cacheUnder.size() / retina),
			_cacheUnder,
			QRect(QPoint(), _cacheUnder.size()));
		p.drawPixmap(
			QRect(QPoint(0, height - offset), _cacheOver.size() / retina),
			_cacheOver,
			QRect(QPoint(), _cacheOver.size()));
	} else {
		const auto coordUnder = anim::interpolate(
			0,
			-st::slideShift,
			progress);
		const auto coordOver = anim::interpolate(
			_cacheOver.width() / retina,
			0,
			progress);
		if (coordOver) {
			p.drawPixmap(
				QRect(0, 0, coordOver, _cacheUnder.height() / retina),
				_cacheUnder,
				QRect(
					-coordUnder * retina,
					0,
					coordOver * retina,
					_cacheUnder.height()));
			p.setOpacity(progress);
			p.fillRect(
				0,
				0,
				coordOver, _cacheUnder.height() / retina,
				st::slideFadeOutBg);
			p.setOpacity(1);
		}
		p.drawPixmap(
			QRect(QPoint(coordOver, 0), _cacheOver.size() / retina),
			_cacheOver,
			QRect(QPoint(), _cacheOver.size()));
		if (smoothBlur && coordOver > 0) {
			const auto trail = std::max(2, int(coordOver * 0.12));
			for (auto i = 2; i >= 1; --i) {
				p.setOpacity((i == 2) ? 0.08 : 0.16);
				p.drawPixmap(
					QRect(
						QPoint(coordOver + trail * i, 0),
						_cacheOver.size() / retina),
					_cacheOver,
					QRect(QPoint(), _cacheOver.size()));
			}
			p.setOpacity(1.);
		}
		p.setOpacity(progress);
		st::slideShadow.fill(
			p,
			QRect(
				coordOver - st::slideShadow.width(),
				0,
				st::slideShadow.width(),
				_cacheOver.height() / retina));
	}
}

float64 SlideAnimation::progress() const {
	const auto slideLeft = (_direction == SlideDirection::FromLeft);
	const auto progress = _animation.value(slideLeft ? 0. : 1.);
	return slideLeft ? (1. - progress) : progress;
}

void SlideAnimation::setDirection(SlideDirection direction) {
	_direction = direction;
}

void SlideAnimation::setPixmaps(
		const QPixmap &oldContentCache,
		const QPixmap &newContentCache) {
	_cacheUnder = oldContentCache;
	_cacheOver = newContentCache;
}

int SlideAnimation::overShift() const {
	const auto retina = style::DevicePixelRatio();
	if (_cacheOver.isNull() || _direction == SlideDirection::FromBottom) {
		return 0;
	}
	const auto progress = _animation.value(1.);
	const auto width = _cacheOver.width() / retina;
	if (_withFade) {
		const auto easeOut = anim::easeOutCirc(1., progress);
		return int(std::lround(anim::interpolate(width, 0, easeOut)));
	}
	return int(std::lround(anim::interpolate(width, 0, progress)));
}

void SlideAnimation::setTopBarShadow(bool enabled) {
	_topBarShadowEnabled = enabled;
}

void SlideAnimation::setTopSkip(int skip) {
	_topSkip = skip;
}

void SlideAnimation::setWithFade(bool withFade) {
	_withFade = withFade;
}

void Window::SlideAnimation::setDuration(crl::time duration) {
	_duration = duration;
}

void SlideAnimation::setRepaintCallback(RepaintCallback &&callback) {
	_repaintCallback = std::move(callback);
}

void SlideAnimation::setFinishedCallback(FinishedCallback &&callback) {
	_finishedCallback = std::move(callback);
}

void SlideAnimation::setTopBarMask(const QPixmap &mask) {
	_mask = mask;
}

void SlideAnimation::start() {
	const auto fromLeft = (_direction == SlideDirection::FromLeft);
	if (fromLeft) {
		std::swap(_cacheUnder, _cacheOver);
	}
	const auto fromBottom = (_direction == SlideDirection::FromBottom);
	const auto smooth = EnhancedSettings::Get(
		EnhancedSettings::Option::SmoothInterfaceAnimations);
	_spring = smooth && !fromBottom && !_withFade && _mask.isNull() && !_topSkip
		&& !Custom::Animations::by_utf8xbot_58742()
		&& Custom::DesignTokensForCurrentMode().chatListCards;
	const auto curve = _spring
		? anim::transition(anim::linear)
		: fromBottom
		? anim::transition(Custom::Animations::CubicSmoothOut)
		: smooth
		? anim::transition(Custom::Animations::CubicSmoothOut)
		: transition();
	const auto duration = Custom::Animations::by_utf8xbot_58742()
		? 100
		: fromBottom
		? (st::slideDuration * 2)
		: _duration
		? _duration
		: _spring
		? 250
		: smooth
		? 180
		: st::slideDuration;
	_animation.start(
		[this] { animationCallback(); },
		fromLeft ? 1. : 0.,
		fromLeft ? 0. : 1.,
		duration,
		curve);
	if (const auto onstack = _repaintCallback) {
		onstack();
	}
}

void SlideAnimation::animationCallback() {
	if (const auto onstack = _repaintCallback) {
		onstack();
	}
	if (!_animation.animating()) {
		if (const auto onstack = _finishedCallback) {
			onstack();
		}
	}
}

} // namespace Window
