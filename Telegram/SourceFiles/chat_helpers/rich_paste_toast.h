/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class QMimeData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class InputField;
} // namespace Ui

namespace ChatHelpers {

enum class RichPasteOffer : uchar {
	Editor,
	Markdown,
	Field,
	Plain,
};

struct RichPasteDecision {
	RichPasteOffer offer = RichPasteOffer::Editor;
	TextWithTags markdown;
};

struct RichPasteToastArgs {
	not_null<Main::Session*> session;
	not_null<QWidget*> parent;
	rpl::producer<int> bottomOffset;
	rpl::producer<> cancel;
	RichPasteOffer offer = RichPasteOffer::Editor;
	Fn<void()> action;
};

[[nodiscard]] std::optional<RichPasteDecision> MimeDataRichPasteOffer(
	not_null<Main::Session*> session,
	not_null<const QMimeData*> data);

[[nodiscard]] bool TryApplyInlineFormattedPaste(
	Fn<void()> openArticle,
	not_null<Main::Session*> session,
	not_null<Ui::InputField*> field,
	not_null<const QMimeData*> data,
	const QString &plainText);

[[nodiscard]] TextWithTags TextWithTagsReplaced(
	const TextWithTags &original,
	int from,
	int till,
	const TextWithTags &with);

[[nodiscard]] std::shared_ptr<QMimeData> CloneMimeData(
	not_null<const QMimeData*> data);

class RichPasteOfferThrottle {
public:
	[[nodiscard]] bool take();

private:
	crl::time _lastShown = 0;
};

void ShowRichPasteToast(RichPasteToastArgs &&args);

} // namespace ChatHelpers
