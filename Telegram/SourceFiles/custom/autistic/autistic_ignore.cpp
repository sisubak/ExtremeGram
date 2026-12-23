/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/autistic/autistic_ignore.h"

#include "base/flat_map.h"
#include "custom/autistic/autistic_ignore_command.h"
#include "custom/autistic/autistic_mode.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/storage_account.h"

#include <QStringList>

namespace Autistic {
namespace {

constexpr auto kIgnoredKey = "extremegram.autistic.ignored";

QStringList IgnoredIds(Main::Session &session) {
	return session.local().readPref<QString>(kIgnoredKey).split(
		QLatin1Char(','),
		Qt::SkipEmptyParts);
}

QString IgnoredId(PeerId id) {
	return QString::number(SerializePeerId(id));
}

} // namespace

bool IsIgnored(not_null<PeerData*> peer) {
	if (!peerToUser(peer->id)) {
		return false;
	}
	const auto session = &peer->session();
	const auto saved = session->local().readPref<QByteArray>(kIgnoredKey);
	if (saved.isEmpty()) {
		return false;
	}
	static base::flat_map<Main::Session*, IgnoredIndex> indices;
	const auto [i, inserted] = indices.try_emplace(session);
	if (inserted) {
		session->lifetime().add([session] { indices.remove(session); });
	}
	return i->second.contains(saved, SerializePeerId(peer->id));
}

bool SetIgnored(
		not_null<Main::Session*> session,
		UserId userId,
		bool ignored) {
	Expects(userId != 0);

	auto ids = IgnoredIds(*session);
	const auto id = IgnoredId(peerFromUser(userId));
	if (!UpdateIgnoredIds(ids, id, ignored)) {
		return false;
	}
	if (ids.isEmpty()) {
		session->local().clearPref(kIgnoredKey);
	} else {
		session->local().writePref<QString>(
			kIgnoredKey,
			ids.join(QLatin1Char(',')));
	}
	Autistic::RequestRelayout();
	return true;
}

QString IgnoredListText(not_null<Main::Session*> session) {
	auto ids = IgnoredIds(*session);
	ids.removeDuplicates();
	auto names = QStringList();
	for (const auto &text : ids) {
		auto ok = false;
		const auto serialized = text.toULongLong(&ok);
		const auto id = ok ? DeserializePeerId(serialized) : PeerId();
		if (!peerToUser(id)) {
			continue;
		}
		const auto peer = session->data().peerLoaded(id);
		names.push_back((peer && !peer->name().isEmpty())
			? peer->name()
			: QString::number(peerToUser(id).bare));
	}
	if (names.isEmpty()) {
		return tr::lng_extremegram_autistic_ignore_empty(tr::now);
	}
	return tr::lng_extremegram_autistic_ignore_list(
		tr::now,
		lt_amount,
		QString::number(names.size()),
		lt_names,
		names.join(u", "_q));
}

int IgnoredCount(not_null<Main::Session*> session) {
	return IgnoredIds(*session).size();
}

} // namespace Autistic
