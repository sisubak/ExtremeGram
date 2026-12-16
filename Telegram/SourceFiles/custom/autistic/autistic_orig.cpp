/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/autistic/autistic_orig.h"

#include "base/flat_map.h"
#include "core/enhanced_settings.h"
#include "custom/autistic/autistic_mode.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "styles/style_chat.h"
#include "styles/style_basic.h"
#include "styles/style_layers.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <memory>
#include <utility>

namespace Autistic {
namespace {

auto &Originals(not_null<HistoryItem*> item) {
	using Versions = base::flat_map<FullMsgId, std::vector<TextWithEntities>>;
	static auto cache = base::flat_map<Main::Session*, std::unique_ptr<Versions>>();
	const auto session = &item->history()->session();
	auto &versions = cache[session];
	if (!versions) {
		versions = std::make_unique<Versions>();
		session->lifetime().add([session] { cache.remove(session); });
	}
	return *versions;
}

} // namespace

void RememberOriginal(not_null<HistoryItem*> item, TextWithEntities text) {
	auto &versions = Originals(item)[item->fullId()];
	if (!versions.empty() && versions.back().text == text.text) {
		return;
	}
	versions.push_back(std::move(text));
	if (versions.size() > 32) {
		versions.erase(versions.begin());
	}
}

std::optional<TextWithEntities> OriginalFor(not_null<HistoryItem*> item) {
	const auto &map = Originals(item);
	const auto i = map.find(item->fullId());
	if (i == map.end() || i->second.empty()) {
		return std::nullopt;
	}
	return i->second.back();
}

std::vector<TextWithEntities> OriginalHistoryFor(not_null<HistoryItem*> item) {
	const auto &map = Originals(item);
	const auto i = map.find(item->fullId());
	return (i == map.end())
		? std::vector<TextWithEntities>()
		: i->second;
}

bool ShowOrigFor(not_null<HistoryItem*> item) {
	if (!on(EnhancedSettings::Option::AutisticShowOrig)
		|| item->isService()
		|| item->out()
		|| item->originalText().text.isEmpty()) {
		return false;
	}
	const auto original = OriginalFor(item);
	return original.has_value() && !original->text.isEmpty();
}

void ShowOriginalHistory(not_null<HistoryItem*> item) {
	const auto versions = OriginalHistoryFor(item);
	const auto window = item->history()->session().tryResolveWindow(
		item->history()->peer);
	if (!window || versions.empty()) {
		return;
	}
	auto text = QString();
	for (auto i = 0; i != int(versions.size()); ++i) {
		if (i > 0) {
			text += QString::fromUtf8("\n\n");
		}
		text += tr::lng_extremegram_orig_version(
			tr::now,
			lt_index,
			QString::number(i + 1),
			lt_total,
			QString::number(int(versions.size())))
			+ QString::fromUtf8("\n");
		text += versions[i].text;
	}
	window->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_extremegram_orig_history());
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			text,
			st::boxLabel));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

int OrigQuoteHeight() {
	return st::messageQuoteStyle.padding.top()
		+ st::msgDateFont->height
		+ 2 * st::lineWidth
		+ st::msgFont->height
		+ st::messageQuoteStyle.padding.bottom();
}

int OrigTopSkip() {
	return 4 * st::lineWidth;
}

int OrigExtraHeight() {
	return OrigQuoteHeight() + OrigTopSkip();
}

} // namespace Autistic
