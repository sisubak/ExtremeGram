#include "custom/autistic/autistic_ignore_command.h"
#include "tests/test_named_checks.hpp"

namespace {

using namespace Autistic;
using Kind = IgnoreTarget::Kind;

constexpr auto kMaxUserId = quint64(0xFFFFFFFFFFFFULL);

QString CheckCommands() {
	for (const auto text : {
			u"!unignore @Example", u"  !UNIGNORE   @Example  ",
			u"!unignore\t@Example", u"!unignore\u00a0@Example",
			u"!unignore@Example" }) {
		const auto command = ParseModeCommand(text);
		if (command.name != QStringLiteral("unignore")
			|| command.args != QStringLiteral("@Example")
			|| ParseIgnoreTarget(command.args, true, CommandReply::Matched,
				kMaxUserId).kind != Kind::Username) {
			return QStringLiteral("Username after a command or legacy alias");
		}
	}
	for (const auto text : { u"", u"!", u"! unignore @user", u"hey !ignore @user" }) {
		if (!ParseModeCommand(text).name.isEmpty()) {
			return QStringLiteral("Ordinary message parsed as a command");
		}
	}
	const auto mute = ParseModeCommand(u"!Mute @Some_1   1h\nspam");
	if (mute.name != QStringLiteral("mute")
		|| mute.args != QStringLiteral("@Some_1 1h spam")
		|| ParseModeCommand(u"!ignoreAll @example").name == QStringLiteral("ignore")
		|| !ParseModeCommand(u"!ignore ").args.isEmpty()) {
		return QStringLiteral("Command boundary or argument order");
	}
	return {};
}

QString CheckMentionCompletion() {
	if (CompleteCommandMention(u"!unignore @ex", u"Example", 123)
			!= QStringLiteral("!unignore @Example ")
		|| CompleteCommandMention(u"!unignore @Ив", {}, 123)
			!= QStringLiteral("!unignore 123 ")
		|| CompleteCommandMention(u"!ignore @ex", u"Example", 123, true)
			!= QStringLiteral("!ignore 123 ")
		|| CompleteCommandMention(u"!mute @Ив", {}, 123)
			!= QStringLiteral("!mute @")
		|| CompleteCommandMention(u"!mute @ex", u"Example", 123, true)
			!= QStringLiteral("!mute @Example ")
		|| CompleteCommandMention(u"!IGNORE   @", {}, 5234567890ULL)
			!= QStringLiteral("!ignore 5234567890 ")) {
		return QStringLiteral("Expected a space before the username or ID");
	}
	for (const auto text : {
			u"hello @ex", u"!ignore", u"!ignore @one @ex", u"!ignore 1 @ex",
			u"!whois @ex", u"!ignored @ex", u"!mute 5m @ex" }) {
		if (!CompleteCommandMention(text, u"Example", 123).isEmpty()) {
			return QStringLiteral("Replaced an unrelated mention");
		}
	}
	return {};
}

QString CheckTargets() {
	for (const auto unignore : { false, true }) {
		const auto parse = [&](QStringView args, CommandReply reply) {
			return ParseIgnoreTarget(args, unignore, reply, kMaxUserId);
		};
		const auto empty = unignore ? Kind::Invalid : Kind::List;
		if (parse({}, CommandReply::Matched).kind != Kind::Reply
			|| parse({}, CommandReply::None).kind != empty) {
			return QStringLiteral("Empty command or explicit reply");
		}
		if (parse({}, CommandReply::Mismatched).kind != Kind::Invalid) {
			return QStringLiteral("Mismatched reply must not show the list or select a user");
		}
		for (const auto reply : {
				CommandReply::None,
				CommandReply::Matched,
				CommandReply::Mismatched }) {
			const auto target = parse(u"5234567890", reply);
			if (target.kind != Kind::UserId
				|| target.userId != 5234567890ULL
				|| parse(u"@ExAmPle", reply).kind != Kind::Username) {
				return QStringLiteral("Explicit targets take precedence");
			}
			for (const auto invalid : {
					u"0", u"-100123", u"+12", u"name", u"123abc",
					u"12 34", u"@one @two", u"@", u"@@abc", u"@foo-bar",
					u"@one\t@two", u"@123456789012345678901234567890123",
					u"281474976710656",
					u"18446744073709551616" }) {
				if (parse(invalid, reply).kind != Kind::Invalid) {
					return QStringLiteral("Invalid target fell back to reply");
				}
			}
		}
	}
	return {};
}

QString CheckChanges() {
	const auto id = QStringLiteral("36028797018963969");
	const auto other = QStringLiteral("36028797018963970");
	auto ids = QStringList{ other };
	if (!UpdateIgnoredIds(ids, id, true)
		|| UpdateIgnoredIds(ids, id, true)
		|| ids != QStringList{ other, id }) {
		return QStringLiteral("Duplicate addition");
	}
	ids.push_back(id);
	auto restored = ids.join(u',').split(u',', Qt::SkipEmptyParts);
	if (!UpdateIgnoredIds(restored, id, false)
		|| restored != QStringList{ other }
		|| UpdateIgnoredIds(restored, id, false)
		|| !UpdateIgnoredIds(restored, other, false)
		|| !restored.isEmpty()) {
		return QStringLiteral("Removal after restoring duplicate entries");
	}
	return {};
}

QString CheckResolutionOrder() {
	auto first = IgnoreCommandOrder();
	auto second = IgnoreCommandOrder();
	const auto lookup = first.start();
	const auto unrelated = first.start();
	const auto reply = first.start();
	if (!reply(123) || lookup(123) || !unrelated(456) || !second.start()(123)) {
		return QStringLiteral("Stale username lookup or cross-account change");
	}
	const auto older = first.start();
	const auto newer = first.start();
	if (!older(123) || !newer(123)) {
		return QStringLiteral("Ordered resolutions must both apply");
	}
	return {};
}

QString CheckIndex() {
	auto index = IgnoredIndex();
	const auto saved = QByteArray("36028797018963969,,bad,36028797018963970");
	if (!index.contains(saved, 36028797018963969ULL)
		|| !index.contains(saved, 36028797018963970ULL)
		|| index.contains(saved, 0)
		|| index.contains(saved, 36028797018963971ULL)
		|| index.contains("36028797018963970", 36028797018963969ULL)
		|| index.contains({}, 36028797018963970ULL)) {
		return QStringLiteral("Cached membership after a preference change");
	}
	return {};
}

}

int main() {
	return Test::NamedChecks::Run({
		{ "mode commands", CheckCommands },
		{ "ignore mention completion", CheckMentionCompletion },
		{ "ignore targets", CheckTargets },
		{ "ignore list changes", CheckChanges },
		{ "ignore request order", CheckResolutionOrder },
		{ "ignore membership index", CheckIndex },
	});
}
