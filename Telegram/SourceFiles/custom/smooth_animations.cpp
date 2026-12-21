/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/smooth_animations.h"

#include "core/enhanced_settings.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "history/history_item.h"
#include "history/history.h"
#include "data/data_peer.h"
#include "history/view/history_view_element.h"

#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <vector>

namespace Custom::Animations {
namespace {

using AppearKey = std::pair<const void*, FullMsgId>;
constexpr auto kAppearDurationMs = crl::time(180);
constexpr auto kMaxAppearStates = 256;

struct MessageAppearState {
	Ui::Animations::Simple progress;
	bool finished = false;
};

class AppearRegistry final {
public:
	void registerNewItem(AppearKey itemId, Fn<void()> repaintCallback) {
		if (anim::Disabled() || !EnhancedSettings::Get(
				EnhancedSettings::Option::SmoothInterfaceAnimations)) {
			return;
		}
		pruneStates();
		if (_states.find(itemId) == _states.end()
			&& _states.size() >= kMaxAppearStates) {
			return;
		}
		auto &entry = _states[itemId];
		if (entry.finished || entry.progress.animating()) {
			return;
		}
		entry.progress.start(
			[=, this] {
				if (repaintCallback) {
					repaintCallback();
				}
				const auto it = _states.find(itemId);
				if (it != _states.end() && !it->second.progress.animating()) {
					it->second.finished = true;
				}
			},
			0.0,
			1.0,
			kAppearDurationMs,
			anim::linear);
	}

	[[nodiscard]] std::optional<PaintTransform> currentTransform(
			AppearKey itemId) {
		if (anim::Disabled() || !EnhancedSettings::Get(
				EnhancedSettings::Option::SmoothInterfaceAnimations)) {
			_states.clear();
			return std::nullopt;
		}
		const auto it = _states.find(itemId);
		if (it == _states.end() || it->second.finished) {
			return std::nullopt;
		}
		const auto val = it->second.progress.value(1.0);
		if (val >= 0.999 && !it->second.progress.animating()) {
			_states.erase(it);
			return std::nullopt;
		}
		auto transform = ComputeMessageAppear(val);
		if (by_utf8xbot_58742()) {
			transform.translateY = 0.;
		}
		return transform;
	}

private:
	void pruneStates() {
		if (_states.size() < kMaxAppearStates) {
			return;
		}
		auto finished = std::vector<AppearKey>();
		for (const auto &[id, state] : _states) {
			if (state.finished) {
				finished.push_back(id);
			}
		}
		for (const auto &id : finished) {
			_states.erase(id);
		}
	}

	base::flat_map<AppearKey, MessageAppearState> _states;
};

AppearRegistry &GlobalAppearRegistry() {
	static AppearRegistry instance;
	return instance;
}

} // namespace

bool by_utf8xbot_58742() {
	return anim::Disabled() || (EnhancedSettings::Get(
		EnhancedSettings::Option::SmoothInterfaceAnimations)
		&& Core::App().settings().readPref<bool>("extremegram/reduced"));
}

void NotifyMessageAdded(not_null<HistoryItem*> item, Fn<void()> repaint) {
	GlobalAppearRegistry().registerNewItem({ &item->history()->owner(), item->fullId() }, std::move(repaint));
}

void ApplyElementPaintTransform(
		QPainter &p,
		not_null<const HistoryView::Element*> view,
		Fn<void()> paintBody) {
	const auto item = view->data();
	const auto transform = GlobalAppearRegistry().currentTransform(
		{ &item->history()->owner(), item->fullId() });
	if (!transform) {
		paintBody();
		return;
	}

	p.save();
	p.setOpacity(p.opacity() * transform->opacity);
	if (transform->translateY == 0.) {
		paintBody();
		p.restore();
		return;
	}
	const auto groupSend = item->out()
		&& (item->history()->peer->isChat() || item->history()->peer->isMegagroup());
	const auto shift = groupSend ? transform->translateY * 0.6 : 0.;
	const auto ratio = p.device()->devicePixelRatioF();
	const auto snap = [=](double value) { return std::round(value * ratio) / ratio; };
	p.translate(snap(view->hasOutLayout() ? shift : -shift),
		snap(transform->translateY * (groupSend ? 1.2 : 1.)));

	paintBody();
	p.restore();
}

} // namespace Custom::Animations
