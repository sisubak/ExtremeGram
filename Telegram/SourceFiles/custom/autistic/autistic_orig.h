/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "data/data_msg_id.h"
#include "ui/text/text_entity.h"

#include <optional>
#include <vector>

class HistoryItem;

namespace Autistic {

void RememberOriginal(not_null<HistoryItem*> item, TextWithEntities text);
[[nodiscard]] std::optional<TextWithEntities> OriginalFor(not_null<HistoryItem*> item);
[[nodiscard]] std::vector<TextWithEntities> OriginalHistoryFor(not_null<HistoryItem*> item);
[[nodiscard]] bool ShowOrigFor(not_null<HistoryItem*> item);

void ShowOriginalHistory(not_null<HistoryItem*> item);

[[nodiscard]] int OrigQuoteHeight();
[[nodiscard]] int OrigTopSkip();
[[nodiscard]] int OrigExtraHeight();

} // namespace Autistic
