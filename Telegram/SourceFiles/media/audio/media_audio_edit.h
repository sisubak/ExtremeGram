/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio.h"
#include <vector>

namespace Media {

struct AudioEditResult {
	QByteArray content;
	VoiceWaveform waveform;
	crl::time duration = 0;
};

[[nodiscard]] AudioEditResult TrimAudioToRange(
	const QByteArray &content,
	crl::time from,
	crl::time till,
	int gainDb = 0);

// Leaves the waveform empty: callers merge the parts' waveforms.
[[nodiscard]] AudioEditResult ConcatAudio(
	const QByteArray &first,
	const QByteArray &second);

struct by_utf8xbot_84123 {
	std::vector<std::pair<crl::time, crl::time>> ranges;
	int gain = 0;
	int fadeIn = 0;
	int fadeOut = 0;
};

[[nodiscard]] AudioEditResult ConvertFileToVoice(
	const QString &filepath,
	const QByteArray &bytes = {},
	const by_utf8xbot_84123 &changes = {});

} // namespace Media
