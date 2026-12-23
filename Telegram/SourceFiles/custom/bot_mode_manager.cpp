/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/bot_mode_manager.h"
#include "ui/boxes/confirm_box.h"
#include "custom/autistic/autistic_ignore.h"
#include "custom/autistic/autistic_mode.h"
#include "custom/redesign.h"
#include "custom/smooth_animations.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/random.h"
#include "base/weak_ptr.h"
#include "base/unixtime.h"
#include "core/enhanced_settings.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "styles/palette.h"
#include "styles/style_basic.h"
#include "ui/painter.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>

namespace Custom {
namespace {

constexpr auto kBatchSize = 100;
constexpr auto kBatchDelayMs = crl::time(380);
constexpr auto kMaxMessageChars = 3700;

struct IdBirthMark {
	int64_t id = 0;
	int64_t epoch = 0;
};

// Approximate Telegram account creation milestones, measured against
// well-known published ID ranges. Interpolated linearly per segment.
constexpr std::array<IdBirthMark, 74> kIdBirthMarks{{
	{ 0, 1376438400 },
	{ 2768409, 1383264000 },
	{ 7679610, 1388448000 },
	{ 11538514, 1391212800 },
	{ 15835244, 1392854400 },
	{ 23646077, 1393372800 },
	{ 38015510, 1393632000 },
	{ 44634663, 1399334400 },
	{ 46145305, 1400112000 },
	{ 54845238, 1411171200 },
	{ 63263518, 1414368000 },
	{ 101260938, 1425600000 },
	{ 101323197, 1426204800 },
	{ 103151531, 1433289600 },
	{ 109393468, 1438992000 },
	{ 112594714, 1439596800 },
	{ 124872445, 1439769600 },
	{ 125828524, 1444003200 },
	{ 133909606, 1444176000 },
	{ 143445125, 1448928000 },
	{ 148670295, 1452211200 },
	{ 152079341, 1453420800 },
	{ 171295414, 1457481600 },
	{ 181783990, 1460246400 },
	{ 222021233, 1465344000 },
	{ 225034354, 1466208000 },
	{ 278941742, 1473465600 },
	{ 285253072, 1476748800 },
	{ 294851037, 1479513600 },
	{ 297621225, 1481846400 },
	{ 328594461, 1485561600 },
	{ 337808429, 1487635200 },
	{ 341546272, 1487721600 },
	{ 352940995, 1487894400 },
	{ 369669043, 1490918400 },
	{ 400169472, 1501459200 },
	{ 805158066, 1563148800 },
	{ 1974255900, 1633996800 },
	{ 5022636255, 1639094400 },
	{ 5045293264, 1642032000 },
	{ 5047148663, 1649116800 },
	{ 5144324763, 1649203200 },
	{ 5159326926, 1655337600 },
	{ 5340744210, 1666742400 },
	{ 5472518401, 1667347200 },
	{ 5559594088, 1668038400 },
	{ 5567880858, 1674604800 },
	{ 5738347976, 1682380800 },
	{ 5854845236, 1682553600 },
	{ 5891297818, 1683158400 },
	{ 5904140174, 1684540800 },
	{ 6000582627, 1685404800 },
	{ 6188508923, 1687392000 },
	{ 6326011828, 1688688000 },
	{ 6401027363, 1700870400 },
	{ 6451891234, 1701475200 },
	{ 6536173556, 1704931200 },
	{ 6559717847, 1708819200 },
	{ 6606876583, 1710633600 },
	{ 6651640269, 1715990400 },
	{ 6872061796, 1716595200 },
	{ 7078066115, 1725753600 },
	{ 7273085448, 1732147200 },
	{ 7342300216, 1736985600 },
	{ 7591351660, 1742515200 },
	{ 7708562823, 1746835200 },
	{ 7817256746, 1750204800 },
	{ 7834356221, 1756684800 },
	{ 7912577935, 1757894400 },
	{ 8017192943, 1759622400 },
	{ 8117852491, 1760400000 },
	{ 8209194945, 1761436800 },
	{ 8480708838, 1762300800 },
	{ 8559682245, 1762819200 },
}};


[[nodiscard]] QString FormatDurationHuman(int seconds) {
	if (seconds % 86400 == 0) {
		return QString::number(seconds / 86400) + u"д"_q;
	} else if (seconds % 3600 == 0) {
		return QString::number(seconds / 3600) + u"ч"_q;
	} else if (seconds % 60 == 0) {
		return QString::number(seconds / 60) + u"м"_q;
	}
	return QString::number(seconds) + u"с"_q;
}

} // namespace

std::optional<int64> ApproximateRegistrationEpoch(int64 userId) {
	const auto now = int64(base::unixtime::now());
	if (userId <= kIdBirthMarks.front().id) {
		return std::min(int64(kIdBirthMarks.front().epoch), now);
	}
	for (auto i = std::size_t(1); i < kIdBirthMarks.size(); ++i) {
		const auto &right = kIdBirthMarks[i];
		if (userId > right.id) {
			continue;
		}
		const auto &left = kIdBirthMarks[i - 1];
		const auto span = double(right.id - left.id);
		const auto progress = double(userId - left.id) / std::max(span, 1.0);
		const auto epoch = int64(left.epoch)
			+ int64((right.epoch - left.epoch) * progress);
		return std::min(epoch, now);
	}
	const auto &last = kIdBirthMarks.back();
	const auto yearAgo = last.epoch - 365 * 86400;
	auto ref = kIdBirthMarks.front();
	for (const auto &mark : kIdBirthMarks) {
		if (mark.epoch <= yearAgo) {
			ref = mark;
		}
	}
	const auto idsPerSecond = double(last.id - ref.id)
		/ double(std::max<int64>(last.epoch - ref.epoch, 1));
	const auto extraSeconds = int64(
		double(userId - last.id) / std::max(idsPerSecond, 1.0));
	return std::min(int64(last.epoch) + extraSeconds, now);
}

QString FormatRegistrationDay(int64 epoch) {
	return QDateTime::fromSecsSinceEpoch(epoch, Qt::UTC)
		.toString(u"dd.MM.yyyy"_q);
}

QString FormatJoinDateTime(int64 epoch) {
	if (epoch <= 0) {
		return tr::lng_extremegram_bot_mode_date_unknown(tr::now);
	}
	return QDateTime::fromSecsSinceEpoch(epoch, Qt::UTC)
		.toString(u"dd.MM.yyyy HH:mm"_q)
		+ tr::lng_extremegram_bot_mode_date_utc_suffix(tr::now);
}

BotStatsOverlayWidget::BotStatsOverlayWidget(
	QWidget *parent,
	not_null<Main::Session*> session)
: RpWidget(parent)
, _session(session) {
	setFixedHeight(style::ConvertScale(54));
	setAttribute(Qt::WA_TransparentForMouseEvents);
	TokensChanged() | rpl::on_next([=] { update(); }, lifetime());
	hide();
}

void BotStatsOverlayWidget::setPeer(PeerData *peer) {
	if (_peer == peer) {
		return;
	}
	_peer = peer;
	_peerLifetime.destroy();
	_visibilityAnim.stop();
	_barAnim.stop();
	_displayedProgress = 0.0;

	if (!_peer) {
		_snapshot = {};
		hide();
		return;
	}

	auto &mgr = BotModeFor(_session);
	applySnapshot(mgr.currentProgress(_peer->id));

	mgr.progressUpdates(
		_peer->id
	) | rpl::on_next([=](const StatsProgressSnapshot &snap) {
		applySnapshot(snap);
	}, _peerLifetime);
}

void BotStatsOverlayWidget::applySnapshot(const StatsProgressSnapshot &snap) {
	const auto wasActive = _snapshot.active;
	_snapshot = snap;

	if (snap.active != wasActive) {
		if (snap.active) {
			show();
			raise();
		}
		_visibilityAnim.start(
			[=] {
				update();
				if (!_snapshot.active && !_visibilityAnim.animating()) {
					hide();
				}
			},
			snap.active ? 0.0 : 1.0,
			snap.active ? 1.0 : 0.0,
			260,
			Animations::CubicSmoothOut);
	}

	const auto targetProgress = (snap.estimatedTotal > 0)
		? std::clamp(
			static_cast<float64>(snap.scannedMessages) / snap.estimatedTotal,
			0.02,
			1.0)
		: (snap.sendingLeaderboard ? 1.0 : 0.15);

	_barAnim.start(
		[=] {
			_displayedProgress = _barAnim.value(targetProgress);
			update();
		},
		_displayedProgress,
		targetProgress,
		240,
		Animations::CubicSmoothOut);

	if (!snap.active && !_visibilityAnim.animating()) {
		hide();
	}
	update();
}

void BotStatsOverlayWidget::paintEvent(QPaintEvent *) {
	if (width() <= style::ConvertScale(28) || height() <= style::ConvertScale(14)) {
		return;
	}
	const auto alpha = _visibilityAnim.value(_snapshot.active ? 1.0 : 0.0);
	if (alpha <= 0.001) {
		return;
	}

	QPainter p(this);
	PainterHighQualityEnabler hq(p);
	p.setOpacity(alpha);

	const auto marginX = style::ConvertScale(12);
	const auto marginY = style::ConvertScale(6);
	const auto cardRect = QRectF(rect()).adjusted(
		marginX,
		marginY,
		-marginX,
		-marginY);
	const auto tokens = DesignTokensForCurrentMode();
	const auto radius = style::ConvertScaleExact(tokens.radiusId * 1.0);

	auto cardBg = st::windowBgOver->c;
	cardBg.setAlphaF(tokens.cardAlpha);
	if (tokens.botCardAccentMix > 0. && tokens.accent.isValid()) {
		const auto wash = tokens.botCardAccentMix;
		const auto mix = [wash](float64 base, float64 target) {
			return base + (target - base) * wash;
		};
		cardBg.setRedF(mix(cardBg.redF(), tokens.accent.redF()));
		cardBg.setGreenF(mix(cardBg.greenF(), tokens.accent.greenF()));
		cardBg.setBlueF(mix(cardBg.blueF(), tokens.accent.blueF()));
	}
	p.setPen(QPen(st::shadowFg->c, style::ConvertScaleExact(1.0)));
	p.setBrush(cardBg);
	p.drawRoundedRect(cardRect, radius, radius);

	const auto textLeft = cardRect.left() + style::ConvertScale(12);
	const auto textRight = cardRect.right() - style::ConvertScale(12);
	p.setFont(st::semiboldFont);
	p.setPen(st::windowFg->c);

	const auto titleRect = QRectF(
		textLeft,
		cardRect.top() + style::ConvertScale(6),
		textRight - textLeft,
		style::ConvertScale(18));

	auto header = _snapshot.statusText;
	if (_snapshot.waitingRateLimit && _snapshot.waitSecondsLeft > 0) {
		header = tr::lng_extremegram_bot_mode_overlay_waiting(
			tr::now,
			lt_seconds,
			QString::number(_snapshot.waitSecondsLeft),
			lt_amount,
			QString::number(_snapshot.scannedMessages));
	}
	p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, header);

	const auto barHeight = style::ConvertScaleExact(5.0);
	const auto barRect = QRectF(
		textLeft,
		cardRect.bottom() - style::ConvertScale(11),
		textRight - textLeft,
		barHeight);

	auto trackColor = st::windowSubTextFg->c;
	trackColor.setAlphaF(0.22);
	p.setPen(Qt::NoPen);
	p.setBrush(trackColor);
	p.drawRoundedRect(barRect, barHeight / 2.0, barHeight / 2.0);

	const auto fillColor = _snapshot.waitingRateLimit
		? QColor(235, 162, 42)
		: st::windowBgActive->c;
	const auto fillWidth = std::max(
		barHeight,
		barRect.width() * _displayedProgress);
	const auto fillRect = QRectF(
		barRect.left(),
		barRect.top(),
		fillWidth,
		barHeight);
	p.setBrush(fillColor);
	p.drawRoundedRect(fillRect, barHeight / 2.0, barHeight / 2.0);
}

BotModeManager::BotModeManager(not_null<Main::Session*> session)
: _session(session)
, _api(&_session->mtp())
, _countdownTicker([=] {
	auto anyWaiting = false;
	for (auto &[peerId, job] : _jobs) {
		if (job && job->waitingRateLimit && job->waitSecondsLeft > 0) {
			--job->waitSecondsLeft;
			anyWaiting = true;
			reportProgress(*job, job->sendingLeaderboard
				? tr::lng_extremegram_bot_mode_waiting_sending(tr::now)
				: tr::lng_extremegram_bot_mode_waiting_api(tr::now));
		}
	}
	if (!anyWaiting) {
		_countdownTicker.cancel();
	}
})
, _periodicFlushTimer([=] {
	for (const auto peerId : base::take(_dirtyLivePeers)) {
		const auto it = _jobs.find(peerId);
		if (it != _jobs.end() && it->second) {
			saveStats(*it->second);
		}
	}
}) {
	_session->data().newItemAdded(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		onItemAdded(item);
	}, _lifetime);
}

BotModeManager::~BotModeManager() {
	for (const auto peerId : _dirtyLivePeers) {
		const auto it = _jobs.find(peerId);
		if (it != _jobs.end() && it->second) {
			saveStats(*it->second);
		}
	}
}

const std::vector<std::pair<QString, QString>>
	&BotModeManager::CommandHints() {
	static const auto value = std::vector<std::pair<QString, QString>>{
		{ u"account"_q, u"данные автора ответа: ID и регистрация"_q },
		{ u"vxod"_q, u"дата входа автора ответа в группу"_q },
		{ u"ignore"_q, u"добавить в игнор-лист по ответу, @username или ID. Без аргументов — показать список"_q },
		{ u"unignore"_q, u"убрать из игнор-листа по ответу, @username или ID"_q },
		{ u"bot"_q, u"включить бот-команды (!mute, !stats, !stop)"_q },
		{ u"stopbot"_q, u"выключить бот-команды"_q },
		{ u"whois"_q, u"полный профиль автора ответа"_q },
		{ u"mute"_q, u"ограничить ответом: !mute [время] [причина]"_q },
		{ u"stats"_q, u"подсчёт сообщений чата"_q },
		{ u"stop"_q, u"остановить подсчёт статистики"_q },
		{ u"help"_q, u"этот список"_q },
	};
	return value;
}

bool BotModeManager::interceptCommand(
		not_null<History*> history,
		const QString &text,
		FullMsgId replyToId,
		FullMsgId explicitReplyToId,
		Window::SessionController *controller) {
	auto trimmed = text.trimmed();
	if (!trimmed.startsWith(QChar('!'))) {
		return false;
	}
	trimmed = trimmed.simplified();
	const auto isMute = (trimmed.compare(u"!mute"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!mute "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!mute@"_q, Qt::CaseInsensitive);
	const auto isStats = (trimmed.compare(u"!stats"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!stats "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!stats@"_q, Qt::CaseInsensitive);
	const auto isStop = (trimmed.compare(u"!stop"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!stop "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!stop@"_q, Qt::CaseInsensitive);
	const auto isHelp = (trimmed.compare(u"!help"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!help "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!help@"_q, Qt::CaseInsensitive);
	const auto isWhois = (trimmed.compare(u"!whois"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!whois "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!whois@"_q, Qt::CaseInsensitive);
	const auto isAccount = (trimmed.compare(u"!account"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!account "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!account@"_q, Qt::CaseInsensitive);
	const auto isVxod = (trimmed.compare(u"!vxod"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!vxod "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!vxod@"_q, Qt::CaseInsensitive);
	const auto isUnignore = (trimmed.compare(u"!unignore"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!unignore "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!unignore@"_q, Qt::CaseInsensitive);
	const auto isIgnore = (trimmed.compare(u"!ignore"_q, Qt::CaseInsensitive) == 0)
		|| trimmed.startsWith(u"!ignore "_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"!ignore@"_q, Qt::CaseInsensitive);
	const auto isBot = (trimmed.compare(u"!bot"_q, Qt::CaseInsensitive) == 0);
	const auto isStopBot = (trimmed.compare(u"!stopbot"_q, Qt::CaseInsensitive) == 0);
	if (!isMute && !isStats && !isStop && !isHelp && !isWhois
		&& !isAccount && !isVxod && !isIgnore && !isUnignore
		&& !isBot && !isStopBot) {
		return false;
	}
	// Autistic-mode commands are plain text while the mode is off.
	const auto commandsOn = Autistic::on(
		EnhancedSettings::Option::AutisticCommands);
	const auto botModeOn = EnhancedSettings::Get(
		EnhancedSettings::Option::BotMode);
	if ((isBot || isStopBot || isAccount || isVxod || isIgnore || isUnignore)
		&& !commandsOn) {
		return false;
	}
	// !bot / !stopbot toggle the bot-mode preference itself, so they run
	// before the gate below (otherwise they would be unreachable while the
	// mode they enable is off).
	if (isBot || isStopBot) {
		const auto enable = isBot;
		EnhancedSettings::Set(EnhancedSettings::Option::BotMode, enable);
		const auto stopped = enable ? 0 : stopAllScans();
		if (controller) {
			controller->showToast(enable
				? tr::lng_extremegram_bot_mode_enabled(tr::now)
				: (stopped > 0
					? tr::lng_extremegram_bot_mode_disabled_stopped(
						tr::now,
						lt_amount,
						QString::number(stopped))
					: tr::lng_extremegram_bot_mode_disabled(tr::now)));
		}
		return true;
	}
	if (isWhois || isAccount || isVxod || isIgnore || isUnignore || isMute) {
		if (isMute && !botModeOn) {
			return false;
		}
		static const auto separator = QRegularExpression(u"[ @]"_q);
		const auto offset = trimmed.indexOf(separator);
		const auto args = (offset < 0) ? QString() : trimmed.mid(offset).trimmed();
		const auto changing = isIgnore || isUnignore;
		using Reply = Autistic::CommandReply;
		const auto reply = !explicitReplyToId
			? Reply::None
			: (explicitReplyToId == replyToId)
			? Reply::Matched
			: Reply::Mismatched;
		const auto weak = base::make_weak(controller);
		const auto apply = changing
			? Fn<bool(quint64)>(_ignoreOrder.start())
			: Fn<bool(quint64)>();
		const auto dispatch = [=, chatId = history->peer->id](PeerId id) {
			const auto chat = _session->data().history(chatId);
			if (changing) {
				if (!id || apply(id.value)) {
					handleIgnoreCommand(chat, replyToId, weak.get(), isUnignore, id);
				}
				return;
			}
			const auto target = id ? _session->data().peer(id).get() : nullptr;
			if (isMute) {
				handleMuteCommand(chat, args, replyToId, weak.get(), target);
			} else {
				handleWhoisCommand(chat, replyToId, weak.get(), isWhois
					? WhoisStyle::Full
					: isAccount ? WhoisStyle::Account : WhoisStyle::Vxod, target);
			}
		};
		if (changing) {
			using Kind = Autistic::IgnoreTarget::Kind;
			const auto target = Autistic::ParseIgnoreTarget(
				args,
				isUnignore,
				reply,
				PeerId::kChatTypeMask);
			switch (target.kind) {
			case Kind::List:
				if (controller) {
					controller->show(Ui::MakeInformBox(
						Autistic::IgnoredListText(_session)));
				}
				return true;
			case Kind::Invalid:
				dispatch({});
				return true;
			case Kind::UserId:
				dispatch(peerFromUser(UserId(target.userId)));
				return true;
			case Kind::Reply:
			case Kind::Username:
				break;
			}
		}
		if (!args.startsWith(QChar('@'))) {
			const auto item = (reply == Reply::Matched)
				? _session->data().message(replyToId)
				: nullptr;
			if (changing
				&& !item
				&& reply == Reply::Matched
				&& replyToId.peer
				&& IsServerMsgId(replyToId.msg)) {
				_session->api().requestMessageData(
					_session->data().peer(replyToId.peer),
					replyToId.msg,
					crl::guard(_session, [=] {
						const auto loaded = _session->data().message(replyToId);
						dispatch(loaded ? loaded->from()->id : PeerId());
					}));
			} else {
				dispatch(item ? item->from()->id : PeerId());
			}
			return true;
		}
		const auto username = args.section(QChar(' '), 0, 0).mid(1).toLower();
		static const auto valid = QRegularExpression(u"^[a-z0-9_]{1,32}$"_q);
		if (!valid.match(username).hasMatch()) {
			if (controller) {
				controller->showToast(tr::lng_username_not_found(tr::now, lt_user, username));
			}
			return true;
		}
		if (changing) {
			if (const auto i = _ignoreRequests.find(username); i != end(_ignoreRequests)) {
				_api.request(i->second).cancel();
				_ignoreRequests.erase(i);
			}
		}
		const auto request = _api.request(MTPcontacts_ResolveUsername(
			MTP_flags(0),
			MTP_string(username),
			MTP_string()
		)).done([=](const MTPcontacts_ResolvedPeer &result) {
			if (changing) {
				_ignoreRequests.erase(username);
			}
			result.match([&](const MTPDcontacts_resolvedPeer &data) {
				_session->data().processUsers(data.vusers());
				_session->data().processChats(data.vchats());
				if (const auto id = peerFromMTP(data.vpeer())) {
					dispatch(id);
				}
			});
		}).fail([=](const MTP::Error &error) {
			if (changing) {
				_ignoreRequests.erase(username);
			}
			if (weak) {
				weak->showToast(error.code() == 400
					? tr::lng_username_not_found(tr::now, lt_user, username)
					: error.type());
			}
		}).send();
		if (changing) {
			_ignoreRequests[username] = request;
		}
		return true;
	}
	if (isHelp) {
		if (!botModeOn && !commandsOn) {
			return false;
		}
		if (controller) {
			auto text = tr::lng_extremegram_bot_mode_commands_title(tr::now);
			for (const auto &[command, hint] : CommandHints()) {
				text += tr::lng_extremegram_bot_mode_commands_line(
					tr::now,
					lt_command,
					command,
					lt_hint,
					hint);
			}
			controller->show(Ui::MakeInformBox(text));
		}
		return true;
	}
	if (!botModeOn) {
		return false;
	}
	if (isStop) {
		if (stopScan(history->peer->id)) {
			if (controller) {
				controller->showToast(
					tr::lng_extremegram_bot_mode_stats_stopped(tr::now));
			}
		} else if (controller) {
			controller->showToast(
				tr::lng_extremegram_bot_mode_stats_not_active(tr::now));
		}
		return true;
	}
	if (controller) {
		controller->showToast(
			tr::lng_extremegram_bot_mode_stats_started(tr::now));
	}
	return handleStatsCommand(history);
}

std::optional<int> BotModeManager::ParseDurationSeconds(const QString &token) {
	static const QRegularExpression kRegex(u"^(\\d{1,8})([smhdwSMHDW]?)$"_q);
	const auto match = kRegex.match(token.trimmed());
	if (!match.hasMatch()) {
		return std::nullopt;
	}
	const auto amount = match.captured(1).toLongLong();
	if (amount <= 0) {
		return std::nullopt;
	}
	const auto unit = match.captured(2).toLower();
	int64 multiplier = 60;
	if (unit == u"s"_q) {
		multiplier = 1;
	} else if (unit == u"m"_q) {
		multiplier = 60;
	} else if (unit == u"h"_q) {
		multiplier = 3600;
	} else if (unit == u"d"_q) {
		multiplier = 86400;
	} else if (unit == u"w"_q) {
		multiplier = 604800;
	}
	const auto total = std::clamp<int64>(
		amount * multiplier,
		30,
		366LL * 86400LL);
	return static_cast<int>(total);
}

int BotModeManager::ExtractWaitSeconds(const QString &errorType) {
	static const QRegularExpression kWaitRe(
		u"(?:FLOOD_WAIT_|SLOWMODE_WAIT_)(\\d+)"_q);
	const auto m = kWaitRe.match(errorType);
	if (m.hasMatch()) {
		return std::max(1, m.captured(1).toInt());
	}
	return 0;
}

bool BotModeManager::handleMuteCommand(
		not_null<History*> history,
		const QString &argsText,
		FullMsgId replyToId,
		Window::SessionController *controller,
		PeerData *targetPeer) {
	const auto channel = history->peer->asChannel();
	if (!channel || !channel->isMegagroup()) {
		if (controller) {
			controller->showToast(
				tr::lng_extremegram_bot_mode_mute_only_groups(tr::now));
		}
		return true;
	}

	const auto parts = argsText.split(
		QRegularExpression(u"\\s+"_q),
		Qt::SkipEmptyParts);
	auto argIndex = argsText.startsWith(QChar('@')) ? 1 : 0;
	if (!targetPeer) {
		if (controller) {
			controller->showToast(
				tr::lng_extremegram_bot_mode_mute_need_reply(tr::now));
		}
		return true;
	}

	auto durationSec = std::optional<int>();
	if (argIndex < parts.size()) {
		durationSec = ParseDurationSeconds(parts[argIndex]);
	}
	if (durationSec) {
		++argIndex;
	} else {
		durationSec = 4 * 86400;
	}

	const auto reason = (parts.size() > argIndex)
		? parts.mid(argIndex).join(' ')
		: QString();

	const auto untilDate = base::unixtime::now() + *durationSec;
	using Flag = MTPDchatBannedRights::Flag;
	const auto flags = Flag::f_send_messages
		| Flag::f_send_media
		| Flag::f_send_stickers
		| Flag::f_send_gifs
		| Flag::f_send_games
		| Flag::f_send_inline
		| Flag::f_embed_links
		| Flag::f_send_polls
		| Flag::f_send_photos
		| Flag::f_send_videos
		| Flag::f_send_roundvideos
		| Flag::f_send_audios
		| Flag::f_send_voices
		| Flag::f_send_docs
		| Flag::f_send_plain;

	_api.request(MTPchannels_EditBanned(
		channel->inputChannel(),
		targetPeer->input(),
		MTP_chatBannedRights(MTP_flags(flags), MTP_int(untilDate))
	)).done([=, targetName = targetPeer->name(), peer = history->peer](
			const MTPUpdates &result) {
		_session->updates().applyUpdates(result);
		auto report = tr::lng_extremegram_bot_mode_mute_report(
			tr::now,
			lt_user,
			targetName,
			lt_duration,
			FormatDurationHuman(*durationSec));
		if (!reason.isEmpty()) {
			report += tr::lng_extremegram_bot_mode_mute_reason(
				tr::now,
				lt_reason,
				reason);
		}
		sendWithRetry(peer, report, replyToId);
	}).fail([=, peer = history->peer, weak = base::make_weak(controller)](const MTP::Error &error) {
		const auto waitSec = ExtractWaitSeconds(error.type());
		if (waitSec > 0) {
			scheduleRetry(peer->id, waitSec, [=] {
				handleMuteCommand(_session->data().history(peer->id), argsText, replyToId, nullptr, targetPeer);
			});
			return;
		}
		if (weak) {
			weak->showToast(tr::lng_extremegram_bot_mode_mute_failed(
				tr::now,
				lt_error,
				error.type()));
		}
	}).send();

	return true;
}

bool BotModeManager::handleWhoisCommand(
		not_null<History*> history,
		FullMsgId replyToId,
		Window::SessionController *controller,
		WhoisStyle style,
		PeerData *targetPeer) {
	if (!targetPeer) {
		if (controller) {
			controller->showToast(
				tr::lng_extremegram_bot_mode_whois_need_target(tr::now));
		}
		return true;
	}
	const auto user = targetPeer->asUser();
	const auto peer = history->peer;
	if (!user) {
		sendWithRetry(
			peer,
			tr::lng_extremegram_bot_mode_whois_only_users(tr::now),
			replyToId);
		return true;
	}

	const auto userId = peerToUser(user->id).bare;
	auto base = tr::lng_extremegram_bot_mode_whois_bot_no_data(
		tr::now,
		lt_name,
		user->name());
	if (!user->isBot()) {
		const auto registered = ApproximateRegistrationEpoch(userId);
		const auto registeredLine = registered
			? tr::lng_extremegram_bot_mode_whois_registered_approx(
				tr::now,
				lt_date,
				FormatRegistrationDay(*registered))
			: tr::lng_extremegram_bot_mode_whois_registered_unavailable(
				tr::now);
		base = tr::lng_extremegram_bot_mode_whois_account(
			tr::now,
			lt_name,
			user->name(),
			lt_id,
			QString::number(userId),
			lt_registered,
			registeredLine);
	}

	if (style == WhoisStyle::Account) {
		sendWithRetry(peer, base, replyToId);
		return true;
	}
	const auto channel = peer->asChannel();
	if (style == WhoisStyle::Vxod && !(channel && channel->isMegagroup())) {
		sendWithRetry(
			peer,
			tr::lng_extremegram_bot_mode_vxod_only_groups(tr::now),
			replyToId);
		return true;
	}
	if (channel && channel->isMegagroup()) {
		_api.request(MTPchannels_GetParticipant(
			channel->inputChannel(),
			user->input()
		)).done([=, lower = history->peer](
				const MTPchannels_ChannelParticipant &result) {
			const auto &data = result.data();
			channel->owner().processUsers(data.vusers());
			auto joinedLine = tr::lng_extremegram_bot_mode_join_date_unavailable(
				tr::now);
			data.vparticipant().match([&](
					const MTPDchannelParticipant &d) {
				joinedLine = FormatJoinDateTime(d.vdate().v);
			}, [&](const MTPDchannelParticipantAdmin &d) {
				joinedLine = FormatJoinDateTime(d.vdate().v);
			}, [&](const MTPDchannelParticipantBanned &d) {
				joinedLine = FormatJoinDateTime(d.vdate().v);
			}, [&](const MTPDchannelParticipantCreator &) {
				joinedLine = FormatJoinDateTime(-1);
			}, [&](const MTPDchannelParticipantSelf &d) {
				joinedLine = FormatJoinDateTime(d.vdate().v);
			}, [](const auto &) {});
			const auto report = tr::lng_extremegram_bot_mode_join_report(
				tr::now,
				lt_name,
				(style == WhoisStyle::Vxod) ? user->name() : base,
				lt_date,
				joinedLine);
			sendWithRetry(lower, report, FullMsgId());
		}).fail([=, lower = history->peer](const MTP::Error &) {
			const auto report = ((style == WhoisStyle::Vxod)
				? user->name()
				: base) + tr::lng_extremegram_bot_mode_join_not_found(
					tr::now);
			sendWithRetry(lower, report, FullMsgId());
		}).send();
	} else {
		sendWithRetry(peer, base, replyToId);
	}
	return true;
}

bool BotModeManager::handleIgnoreCommand(
		not_null<History*> history,
		FullMsgId replyToId,
		Window::SessionController *controller,
		bool unignore,
		PeerId target) {
	if (!target) {
		if (controller) {
			controller->showToast(unignore
				? tr::lng_extremegram_bot_mode_unignore_need_target(tr::now)
				: tr::lng_extremegram_bot_mode_ignore_need_target(tr::now));
		}
		return true;
	}
	const auto userId = peerToUser(target);
	if (!userId) {
		sendWithRetry(
			history->peer,
			tr::lng_extremegram_bot_mode_ignore_only_users(tr::now),
			replyToId);
		return true;
	}
	const auto user = _session->data().userLoaded(userId);
	const auto named = user && !user->name().isEmpty();
	const auto name = named ? user->name() : QString::number(userId.bare);
	if (!Autistic::SetIgnored(_session, userId, !unignore)) {
		if (controller) {
			controller->showToast(unignore
				? tr::lng_extremegram_bot_mode_not_ignored(tr::now, lt_name, name)
				: tr::lng_extremegram_bot_mode_already_ignored(tr::now, lt_name, name));
		}
		return true;
	}
	const auto text = unignore
		? tr::lng_extremegram_bot_mode_unignored(tr::now, lt_name, name)
		: tr::lng_extremegram_bot_mode_ignored(tr::now, lt_name, name);
	if (named) {
		sendWithRetry(history->peer, text, replyToId);
	} else if (controller) {
		controller->showToast(text);
	}
	return true;
}

bool BotModeManager::handleStatsCommand(not_null<History*> history) {
	const auto peer = history->peer;
	auto &jobPtr = _jobs[peer->id];
	if (jobPtr && jobPtr->active) {
		return true;
	}

	jobPtr = std::make_unique<ScanJob>(ScanJob{
		.peer = peer,
		.offsetId = MsgId(0),
		.scannedMessages = 0,
		.estimatedTotal = 0,
		.active = true,
		.liveTracking = false,
	});

	reportProgress(
		*jobPtr,
		tr::lng_extremegram_bot_mode_count_started(tr::now));
	requestBatch(peer->id);
	return true;
}

bool BotModeManager::stopScan(PeerId peerId) {
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second) {
		return false;
	}
	auto &job = *it->second;
	const auto wasActive = job.active
		|| job.liveTracking
		|| job.sendingLeaderboard
		|| job.waitingRateLimit
		|| (job.currentRequestId != 0)
		|| !job.pendingOutgoingChunks.empty();
	if (job.currentRequestId) {
		_api.request(job.currentRequestId).cancel();
		job.currentRequestId = 0;
	}
	if (const auto timerIt = _batchTimers.find(peerId);
			timerIt != _batchTimers.end() && timerIt->second) {
		timerIt->second->cancel();
	}
	if (const auto timerIt = _retryTimers.find(peerId);
			timerIt != _retryTimers.end() && timerIt->second) {
		timerIt->second->cancel();
	}
	if (const auto timerIt = _chunkTimers.find(peerId);
			timerIt != _chunkTimers.end() && timerIt->second) {
		timerIt->second->cancel();
	}
	_retryCallbacks.erase(peerId);
	job.active = false;
	job.liveTracking = false;
	job.sendingLeaderboard = false;
	job.waitingRateLimit = false;
	job.waitSecondsLeft = 0;
	job.pendingOutgoingChunks.clear();
	job.countedMsgIds.clear();
	_dirtyLivePeers.erase(peerId);
	saveStats(job);
	return wasActive;
}

int BotModeManager::stopAllScans() {
	auto peers = std::vector<PeerId>();
	peers.reserve(_jobs.size());
	for (const auto &[peerId, job] : _jobs) {
		if (job) {
			peers.push_back(peerId);
		}
	}
	auto stopped = 0;
	for (const auto peerId : peers) {
		if (stopScan(peerId)) {
			++stopped;
		}
	}
	return stopped;
}

void BotModeManager::requestBatch(PeerId peerId) {
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second || !it->second->active) {
		return;
	} else if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
		stopScan(peerId);
		return;
	}
	auto &job = *it->second;
	job.waitingRateLimit = false;
	job.waitSecondsLeft = 0;

	job.currentRequestId = _api.request(MTPmessages_GetHistory(
		job.peer->input(),
		MTP_int(job.offsetId.bare),
		MTP_int(0),
		MTP_int(0),
		MTP_int(kBatchSize),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0)
	)).done([=](const MTPmessages_Messages &result) {
		const auto jobIt = _jobs.find(peerId);
		if (jobIt == _jobs.end() || !jobIt->second) {
			return;
		}
		auto &st = *jobIt->second;
		if (!st.active) {
			return;
		} else if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
			st.currentRequestId = 0;
			stopScan(peerId);
			return;
		}

		const QVector<MTPMessage> *messagesList = nullptr;
		int totalCount = st.estimatedTotal;

		result.match([&](const MTPDmessages_messages &d) {
			_session->data().processUsers(d.vusers());
			_session->data().processChats(d.vchats());
			messagesList = &d.vmessages().v;
			totalCount = std::max(totalCount, int(messagesList->size()));
		}, [&](const MTPDmessages_messagesSlice &d) {
			_session->data().processUsers(d.vusers());
			_session->data().processChats(d.vchats());
			messagesList = &d.vmessages().v;
			totalCount = d.vcount().v;
		}, [&](const MTPDmessages_channelMessages &d) {
			_session->data().processUsers(d.vusers());
			_session->data().processChats(d.vchats());
			messagesList = &d.vmessages().v;
			totalCount = d.vcount().v;
		}, [&](const MTPDmessages_messagesNotModified &) {});

		st.estimatedTotal = std::max(st.estimatedTotal, totalCount);

		if (!messagesList || messagesList->isEmpty()) {
			finishScan(peerId);
			return;
		}

		MsgId minId = st.offsetId;
		for (const auto &mtpMsg : *messagesList) {
			mtpMsg.match([&](const MTPDmessage &m) {
				const auto msgId = MsgId(m.vid().v);
				if (!minId || msgId < minId) {
					minId = msgId;
				}
				if (!st.countedMsgIds.emplace(msgId).second) {
					return;
				}
				++st.scannedMessages;

				PeerId authorPeerId = 0;
				if (const auto fromId = m.vfrom_id()) {
					authorPeerId = peerFromMTP(*fromId);
				} else {
					authorPeerId = peerFromMTP(m.vpeer_id());
				}
				if (!authorPeerId) {
					return;
				}
				const auto authorPeer = _session->data().peerLoaded(
					authorPeerId);
				auto &entry = st.counts[authorPeerId];
				entry.peerId = authorPeerId;
				if (authorPeer) {
					entry.name = authorPeer->name();
					entry.username = authorPeer->username();
				} else if (entry.name.isEmpty()) {
					entry.name = u"ID "_q + QString::number(authorPeerId.value);
				}
				++entry.count;
			}, [&](const MTPDmessageService &m) {
				const auto msgId = MsgId(m.vid().v);
				if (!minId || msgId < minId) {
					minId = msgId;
				}
			}, [&](const MTPDmessageEmpty &m) {
				const auto msgId = MsgId(m.vid().v);
				if (!minId || msgId < minId) {
					minId = msgId;
				}
			});
		}

		st.offsetId = minId;
		if (st.scannedMessages % (kBatchSize * 10) == 0) {
			saveStats(st);
		}
		reportProgress(
			st,
			tr::lng_extremegram_bot_mode_count_progress(
				tr::now,
				lt_progress,
				QString::number(st.scannedMessages),
				lt_total,
				QString::number(std::max(st.scannedMessages, st.estimatedTotal)),
				lt_amount,
				QString::number(st.counts.size())));

		if (messagesList->size() < kBatchSize || minId.bare <= 1) {
			finishScan(peerId);
			return;
		}

		auto &timer = _batchTimers[peerId];
		if (!timer) {
			timer = std::make_unique<base::Timer>([=] {
				requestBatch(peerId);
			});
		}
		timer->callOnce(kBatchDelayMs);
	}).fail([=](const MTP::Error &error) {
		const auto jobIt = _jobs.find(peerId);
		if (jobIt == _jobs.end() || !jobIt->second) {
			return;
		} else if (!jobIt->second->active) {
			return;
		} else if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
			stopScan(peerId);
			return;
		}
		const auto waitSec = ExtractWaitSeconds(error.type());
		scheduleRetry(peerId, (waitSec > 0) ? waitSec : 3, [=] {
			requestBatch(peerId);
		});
	}).send();
}

void BotModeManager::scheduleRetry(
		PeerId peerId,
		int seconds,
		Fn<void()> retryFn) {
	const auto it = _jobs.find(peerId);
	if (it != _jobs.end() && it->second) {
		it->second->waitingRateLimit = true;
		it->second->waitSecondsLeft = seconds + 1;
		reportProgress(
			*it->second,
			tr::lng_extremegram_bot_mode_waiting_seconds(
				tr::now,
				lt_seconds,
				QString::number(seconds + 1)));
	}

	if (!_countdownTicker.isActive()) {
		_countdownTicker.callEach(1000);
	}

	_retryCallbacks[peerId] = std::move(retryFn);
	auto &timer = _retryTimers[peerId];
	timer = std::make_unique<base::Timer>([=] {
		if (const auto cbIt = _retryCallbacks.find(peerId);
				cbIt != _retryCallbacks.end()) {
			auto fn = std::move(cbIt->second);
			_retryCallbacks.erase(cbIt);
			if (fn) {
				fn();
			}
		}
	});
	timer->callOnce((seconds + 1) * crl::time(1000));
}

void BotModeManager::finishScan(PeerId peerId) {
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second) {
		return;
	}
	auto &job = *it->second;
	if (!job.active) {
		return;
	} else if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
		stopScan(peerId);
		return;
	}
	job.liveTracking = true;
	job.sendingLeaderboard = true;
	saveStats(job);

	std::vector<UserStatEntry> sorted;
	sorted.reserve(job.counts.size());
	for (const auto &[_, entry] : job.counts) {
		if (entry.count > 0) {
			sorted.push_back(entry);
		}
	}
	std::sort(
		sorted.begin(),
		sorted.end(),
		[](const UserStatEntry &a, const UserStatEntry &b) {
			return (a.count != b.count) ? (a.count > b.count) : (a.name < b.name);
		});

	job.pendingOutgoingChunks.clear();
	auto currentChunk = tr::lng_extremegram_bot_mode_leaderboard_header(
		tr::now,
		lt_amount,
		QString::number(job.scannedMessages),
		lt_users,
		QString::number(sorted.size()));

	int rank = 1;
	for (const auto &u : sorted) {
		const auto handle = u.username.isEmpty()
			? u.name
			: tr::lng_extremegram_bot_mode_user_handle(
				tr::now,
				lt_name,
				u.name,
				lt_username,
				u.username);
		const auto line = tr::lng_extremegram_bot_mode_leaderboard_line(
			tr::now,
			lt_index,
			QString::number(rank++),
			lt_name,
			handle,
			lt_amount,
			QString::number(u.count));

		if (currentChunk.size() + line.size() > kMaxMessageChars) {
			job.pendingOutgoingChunks.push_back(currentChunk);
			currentChunk = tr::lng_extremegram_bot_mode_leaderboard_continued(
				tr::now) + line;
		} else {
			currentChunk += line;
		}
	}
	if (!currentChunk.trimmed().isEmpty()) {
		job.pendingOutgoingChunks.push_back(currentChunk);
	}

	reportProgress(
		job,
		tr::lng_extremegram_bot_mode_leaderboard_sending(tr::now));
	sendChunk(peerId);
}

void BotModeManager::sendChunk(PeerId peerId) {
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second) {
		return;
	}
	auto &job = *it->second;
	if (!job.active) {
		return;
	} else if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
		stopScan(peerId);
		return;
	}
	if (job.pendingOutgoingChunks.empty()) {
		job.active = false;
		job.sendingLeaderboard = false;
		job.waitingRateLimit = false;
		saveStats(job);
		reportProgress(
			job,
			tr::lng_extremegram_bot_mode_count_finished(tr::now));
		return;
	}

	const auto nextText = job.pendingOutgoingChunks.front();
	job.pendingOutgoingChunks.erase(job.pendingOutgoingChunks.begin());
	sendWithRetry(job.peer, nextText, FullMsgId());
	scheduleChunk(peerId, 1);
}

void BotModeManager::scheduleChunk(PeerId peerId, int seconds) {
	auto &timer = _chunkTimers[peerId];
	timer = std::make_unique<base::Timer>([=] {
		sendChunk(peerId);
	});
	timer->callOnce(seconds * crl::time(1000));
}

void BotModeManager::sendWithRetry(
		not_null<PeerData*> peer,
		const QString &text,
		FullMsgId replyTo) {
	auto message = Api::MessageToSend(Api::SendAction(
		_session->data().history(peer)));
	message.textWithTags = TextWithTags{ text, {} };
	message.action.clearDraft = false;
	if (replyTo) {
		message.action.replyTo = FullReplyTo{ .messageId = replyTo };
	}
	_session->api().sendMessage(std::move(message));
}

void BotModeManager::loadStats(not_null<PeerData*> peer) {
	if (_jobs.contains(peer->id)) {
		return;
	}
	const auto path = statsDirPath() + u"/stats_"_q
		+ QString::number(peer->id.value) + u".json"_q;
	QFile f(path);
	if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	auto job = std::make_unique<ScanJob>(ScanJob{
		.peer = peer,
		.scannedMessages = root[u"scanned_messages"_q].toInt(),
		.active = false,
		.liveTracking = root[u"live_tracking"_q].toBool(true),
	});
	const auto arr = root[u"leaderboard"_q].toArray();
	for (const auto &val : arr) {
		const auto obj = val.toObject();
		const auto uid = PeerId(obj[u"peer_id"_q].toString().toULongLong());
		if (!uid) {
			continue;
		}
		job->counts[uid] = UserStatEntry{
			.peerId = uid,
			.name = obj[u"name"_q].toString(),
			.username = obj[u"username"_q].toString(),
			.count = obj[u"count"_q].toInteger(),
		};
	}
	_jobs[peer->id] = std::move(job);
}

void BotModeManager::onItemAdded(not_null<HistoryItem*> item) {
	if (!EnhancedSettings::Get(EnhancedSettings::Option::BotMode)) {
		return;
	}
	if (!item->isRegular() || !IsServerMsgId(item->id)) {
		return;
	}
	const auto peer = item->history()->peer;
	loadStats(peer);
	const auto peerId = peer->id;
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second || !it->second->liveTracking) {
		return;
	}
	auto &job = *it->second;
	if (!job.countedMsgIds.emplace(item->id).second) {
		return;
	}
	const auto sender = item->displayFrom()
		? not_null<PeerData*>(item->displayFrom())
		: item->from();
	auto &entry = job.counts[sender->id];
	entry.peerId = sender->id;
	entry.name = sender->name();
	entry.username = sender->username();
	++entry.count;
	++job.scannedMessages;

	_dirtyLivePeers.emplace(peerId);
	if (!_periodicFlushTimer.isActive()) {
		_periodicFlushTimer.callOnce(3000);
	}
}

QString BotModeManager::statsDirPath() const {
	const auto dirPath = cWorkingDir() + u"tdata/custom_bot_stats"_q;
	QDir().mkpath(dirPath);
	return dirPath;
}

void BotModeManager::saveStats(const ScanJob &job) const {
	QJsonObject root;
	root[u"peer_id"_q] = QString::number(job.peer->id.value);
	root[u"peer_name"_q] = job.peer->name();
	root[u"scanned_messages"_q] = job.scannedMessages;
	root[u"live_tracking"_q] = job.liveTracking;
	root[u"updated_at"_q] = static_cast<qint64>(base::unixtime::now());

	QJsonArray usersArr;
	for (const auto &[_, entry] : job.counts) {
		QJsonObject u;
		u[u"peer_id"_q] = QString::number(entry.peerId.value);
		u[u"name"_q] = entry.name;
		u[u"username"_q] = entry.username;
		u[u"count"_q] = static_cast<qint64>(entry.count);
		usersArr.append(u);
	}
	root[u"leaderboard"_q] = usersArr;

	const auto path = statsDirPath() + u"/stats_"_q
		+ QString::number(job.peer->id.value) + u".json"_q;
	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	}
}

void BotModeManager::reportProgress(
		const ScanJob &job,
		const QString &status) {
	_progressStream.fire(StatsProgressSnapshot{
		.peerId = job.peer->id,
		.active = job.active,
		.waitingRateLimit = job.waitingRateLimit,
		.sendingLeaderboard = job.sendingLeaderboard,
		.waitSecondsLeft = job.waitSecondsLeft,
		.scannedMessages = job.scannedMessages,
		.estimatedTotal = job.estimatedTotal,
		.uniqueUsers = static_cast<int>(job.counts.size()),
		.statusText = status,
	});
}

rpl::producer<StatsProgressSnapshot> BotModeManager::progressUpdates(
		PeerId peerId) const {
	return _progressStream.events() | rpl::filter([=](
			const StatsProgressSnapshot &s) {
		return s.peerId == peerId;
	});
}

StatsProgressSnapshot BotModeManager::currentProgress(PeerId peerId) const {
	const auto it = _jobs.find(peerId);
	if (it == _jobs.end() || !it->second) {
		return StatsProgressSnapshot{ .peerId = peerId, .active = false };
	}
	const auto &job = *it->second;
	return StatsProgressSnapshot{
		.peerId = peerId,
		.active = job.active,
		.waitingRateLimit = job.waitingRateLimit,
		.sendingLeaderboard = job.sendingLeaderboard,
		.waitSecondsLeft = job.waitSecondsLeft,
		.scannedMessages = job.scannedMessages,
		.estimatedTotal = job.estimatedTotal,
		.uniqueUsers = static_cast<int>(job.counts.size()),
		.statusText = job.waitingRateLimit
			? tr::lng_extremegram_bot_mode_status_waiting(tr::now)
			: tr::lng_extremegram_bot_mode_status_counting(tr::now),
	};
}

BotModeManager &BotModeFor(not_null<Main::Session*> session) {
	static base::flat_map<not_null<Main::Session*>, std::unique_ptr<BotModeManager>> map;
	auto &holder = map[session];
	if (!holder) {
		holder = std::make_unique<BotModeManager>(session);
		session->lifetime().add([session] {
			map.remove(session);
		});
	}
	return *holder;
}

} // namespace Custom
