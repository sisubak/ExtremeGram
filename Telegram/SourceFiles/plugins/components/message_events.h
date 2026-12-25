#pragma once

#include <QtCore/QSet>

namespace Plugins {

enum class MessageEvent { Skip, Incoming, Outgoing };

// One tracker per session. setRealId() keeps the local item and a server
// update may publish it again, even without a view in the current chat.
template <typename Item>
class MessageEvents final {
public:
	[[nodiscard]] MessageEvent added(const Item *item, bool placeholder) {
		if (placeholder || item->isService() || _sent.contains(item)) {
			return MessageEvent::Skip;
		}
		// NewMessageFlags omits Outgoing in Saved Messages.
		const auto sending = item->isSending();
		if (!item->out() && !(sending && item->history()->peer->isSelf())) {
			return MessageEvent::Incoming;
		}
		if (sending) _sent.insert(item);
		return MessageEvent::Outgoing;
	}

	void removed(const Item *item) {
		_sent.remove(item);
	}

private:
	QSet<const Item*> _sent;
};

} // namespace Plugins
