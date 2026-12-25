#include "plugins/components/message_events.h"
#include "tests/test_named_checks.hpp"

namespace {

using namespace Plugins;

struct Item {
	bool self = false;
	bool sending = true;
	bool service = false;
	bool outgoing = true;
	const Item *peer = this;

	bool isSelf() const { return self; }
	bool isSending() const { return sending; }
	bool isService() const { return service; }
	bool out() const { return outgoing; }
	const Item *history() const { return this; }
};

QString CheckLocalDelivery() {
	for (const auto self : { false, true }) {
		auto item = Item{ .self = self, .outgoing = !self };
		auto events = MessageEvents<Item>();
		if (events.added(&item, true) != MessageEvent::Skip
			|| events.added(&item, false) != MessageEvent::Outgoing
			|| events.added(&item, false) != MessageEvent::Skip) {
			return QStringLiteral("Local send, placeholder, or repeated publication");
		}
		item.sending = false;
		if (events.added(&item, false) != MessageEvent::Skip) {
			return QStringLiteral("Server confirmation caused a second delivery");
		}
		events.removed(&item);
		item.outgoing = false;
		if (events.added(&item, false) != MessageEvent::Incoming) {
			return QStringLiteral("New message at a recycled address was lost");
		}
	}
	return {};
}

QString CheckSessions() {
	auto item = Item{ .service = true };
	auto first = MessageEvents<Item>();
	auto second = MessageEvents<Item>();
	if (first.added(&item, false) != MessageEvent::Skip) {
		return QStringLiteral("Service message was dispatched");
	}
	item.service = false;
	if (first.added(&item, false) != MessageEvent::Outgoing) {
		return QStringLiteral("First session missed the outgoing message");
	}
	item.sending = false;
	if (second.added(&item, false) != MessageEvent::Outgoing) {
		return QStringLiteral("Remote outgoing message in other session was lost");
	}
	return {};
}

} // namespace

int main() {
	return Test::NamedChecks::Run({
		{ "local messages and server acknowledgement", CheckLocalDelivery },
		{ "service messages and separate sessions", CheckSessions },
	});
}
