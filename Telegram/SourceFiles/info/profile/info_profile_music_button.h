/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/widgets/buttons.h"
#include "ui/text/format_song_name.h"
#include "ui/text/text.h"
#include "ui/abstract_button.h"

namespace Info::Profile {

struct PillColors {
	QColor fill;
	QColor primary;
	QColor secondary;
};

[[nodiscard]] PillColors ComputePillColors(std::optional<QColor> edge);
void PaintPillBackground(
	QPainter &p,
	const QRect &rect,
	const PillColors &colors);

struct MusicButtonData {
	Ui::Text::FormatSongName name;
};

class MusicButton final : public Ui::RippleButton {
public:
	MusicButton(QWidget *parent, MusicButtonData data, Fn<void()> handler);
	~MusicButton();

	void updateData(MusicButtonData data);
	void setOverrideBg(std::optional<QColor> color);

private:
	void paintEvent(QPaintEvent *e) override;
	int resizeGetHeight(int newWidth) override;
	void onStateChanged(State was, StateChangeSource source) override;
	[[nodiscard]] QColor currentBg() const;

	Ui::Text::String _performer;
	Ui::Text::String _title;
	std::optional<QColor> _overrideBg;
	std::optional<QColor> _previousBg;
	Ui::Animations::Simple _bgAnimation;
	Ui::Animations::Simple _overAnimation;

	const QString _noteSymbol;
	const int _noteWidth;

};

} // namespace Info::Profile
