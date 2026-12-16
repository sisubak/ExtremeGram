/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_extremegram.h"

#include "settings/settings_common_session.h"

#include "core/enhanced_settings.h"
#include "custom/anti_spy.h"
#include "custom/nickname_gradient.h"
#include "lang/lang_keys.h"
#include "platform/platform_specific.h"
#include "plugins/plugin_manager.h"
#include "settings/settings_builder.h"
#include "settings/sections/settings_main.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/number_input.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <algorithm>

namespace Settings {
namespace {

using namespace Builder;

Ui::SettingsButton *BuildExtremeGramToggle(
		SectionBuilder &builder,
		Window::SessionController *controller,
		QString id,
		const style::icon *icon,
		rpl::producer<QString> title,
		EnhancedSettings::Key<bool> key,
		QStringList keywords,
		rpl::producer<bool> shown = nullptr) {
	const auto button = builder.addButton({
		.id = std::move(id),
		.title = std::move(title),
		.icon = { icon },
		.toggled = EnhancedSettings::Watch(key),
		.keywords = std::move(keywords),
		.shown = std::move(shown),
	});
	if (!button || !controller) {
		return button;
	}
	button->toggledValue(
	) | rpl::filter([=](bool value) {
		return value != EnhancedSettings::Get(key);
	}) | rpl::on_next([=](bool value) {
		EnhancedSettings::ApplyOption(
			not_null<Window::SessionController*>(controller),
			key,
			value);
	}, button->lifetime());
	return button;
}

void BuildOnlineSpamInterval(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	const auto key = EnhancedSettings::Option::OnlineSpamInterval;
	const auto formatMs = [](int value) {
		return tr::lng_extremegram_online_spam_interval_ms(
			tr::now,
			lt_amount,
			QString::number(value));
	};
	const auto valueLabel = controller
		? controller->lifetime().make_state<rpl::event_stream<QString>>()
		: nullptr;
	auto label = rpl::producer<QString>(
		rpl::single(formatMs(EnhancedSettings::Get(key))));
	if (valueLabel) {
		label = valueLabel->events_starting_with(
			formatMs(EnhancedSettings::Get(key)));
	}
	const auto button = builder.addButton({
		.id = u"extremegram/online-spam-interval"_q,
		.title = tr::lng_extremegram_online_spam_interval(),
		.icon = { &st::menuIconSchedule },
		.label = std::move(label),
		.keywords = { u"online"_q, u"ms"_q, u"interval"_q },
	});
	if (!button || !controller) {
		return;
	}
	builder.scope([&] {
		const auto container = builder.container();
		if (!container) {
			return;
		}
		const auto wrap = container->add(
			object_ptr<Ui::FixedHeightWidget>(
				container,
				st::defaultInputField.heightMin),
			st::settingsBigScalePadding);
		const auto input = Ui::CreateChild<Ui::NumberInput>(
			wrap,
			st::defaultInputField,
			rpl::single(
				tr::lng_extremegram_online_spam_interval_placeholder(tr::now)),
			QString::number(EnhancedSettings::Get(key)),
			60000);
		input->setAccessibleName(EnhancedSettings::OptionTitle(key.id));
		wrap->widthValue(
		) | rpl::on_next([=](int width) {
			input->resize(width, input->height());
			input->moveToLeft(0, 0);
		}, wrap->lifetime());

		const auto apply = crl::guard(controller, [=] {
			const auto text = input->getLastText();
			const auto current = EnhancedSettings::Get(key);
			const auto value = text.isEmpty()
				? current
				: std::clamp(text.toInt(), 1000, 60000);
			if (value != current) {
				EnhancedSettings::ApplyOption(
					not_null<Window::SessionController*>(controller),
					key,
					value);
			}
			input->setText(QString::number(EnhancedSettings::Get(key)));
		});
		QObject::connect(
			input,
			&Ui::NumberInput::submitted,
			[=](Qt::KeyboardModifiers) { apply(); });
		QObject::connect(input, &Ui::NumberInput::blurred, apply);
		EnhancedSettings::Changes(key) | rpl::on_next([=] {
			const auto value = EnhancedSettings::Get(key);
			if (input->getLastText().toInt() != value) {
				input->setText(QString::number(value));
			}
			if (valueLabel) {
				valueLabel->fire(formatMs(value));
			}
		}, input->lifetime());
	}, EnhancedSettings::Watch(EnhancedSettings::Option::OnlineSpam));
}

void BuildExtremeGramSection(SectionBuilder &builder) {
	const auto controller = builder.controller();

	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"extremegram/interface"_q,
		.title = tr::lng_settings_interface(),
		.keywords = { u"animation"_q, u"interface"_q, u"online"_q },
	});
	builder.addButton({
		.id = u"extremegram/redesign"_q,
		.title = tr::lng_extremegram_redesign(),
		.icon = { &st::menuIconPalette },
		.label = EnhancedSettings::Watch(
			EnhancedSettings::Option::RedesignMode
		) | rpl::map([](int mode) {
			return (mode == 2)
				? tr::lng_extremegram_redesign_ultra(tr::now)
				: (mode == 1)
				? tr::lng_extremegram_redesign_modern(tr::now)
				: tr::lng_extremegram_redesign_classic(tr::now);
		}),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			controller->uiShow()->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(tr::lng_extremegram_redesign());
				const auto group = std::make_shared<Ui::RadioenumGroup<int>>(
					EnhancedSettings::Get(EnhancedSettings::Option::RedesignMode));
				const auto addMode = [&](int value, tr::phrase<> label) {
					box->verticalLayout()->add(
						object_ptr<Ui::Radioenum<int>>(
							box->verticalLayout(),
							group,
							value,
							label(tr::now),
							st::settingsSendType),
						st::settingsSendTypePadding);
				};
				addMode(
					0,
					tr::lng_extremegram_redesign_classic);
				addMode(
					1,
					tr::lng_extremegram_redesign_modern);
				addMode(
					2,
					tr::lng_extremegram_redesign_ultra);
				group->setChangedCallback([=](int value) {
					EnhancedSettings::ApplyOption(
						not_null<Window::SessionController*>(controller),
						EnhancedSettings::Option::RedesignMode,
						value);
					crl::on_main(box, [=] { box->closeBox(); });
				});
				box->addButton(tr::lng_box_ok(), [=] { box->closeBox(); });
			}));
		},
		.keywords = { u"redesign"_q, u"design"_q, u"theme"_q, u"colors"_q },
	});
	builder.addDividerText(tr::lng_extremegram_redesign_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/smooth-animations"_q,
		&st::menuIconDockBounce,
		tr::lng_settings_smooth_interface_animations(),
		EnhancedSettings::Option::SmoothInterfaceAnimations,
		{ u"animation"_q, u"smooth"_q });
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/smooth-motion-blur"_q,
		&st::menuIconSpoiler,
		tr::lng_extremegram_smooth_motion_blur(),
		EnhancedSettings::Option::SmoothMotionBlur,
		{ u"animation"_q, u"blur"_q, u"motion"_q });
	const auto onlineSpam = BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/online-spam"_q,
		&st::menuIconWhenOnline,
		tr::lng_settings_online_spam(),
		EnhancedSettings::Option::OnlineSpam,
		{ u"online"_q, u"status"_q });
	if (onlineSpam && controller) {
		onlineSpam->toggledValue(
		) | rpl::filter([](bool value) {
			return value;
		}) | rpl::on_next([=](bool) {
			const auto key = EnhancedSettings::Option::OnlineSpamInterval;
			if (EnhancedSettings::Get(key) < 4000) {
				EnhancedSettings::ApplyOption(
					not_null<Window::SessionController*>(controller),
					key,
					4000);
			}
		}, onlineSpam->lifetime());
	}
	BuildOnlineSpamInterval(builder, controller);
	builder.addDividerText(
		rpl::single(tr::lng_extremegram_online_spam_about(tr::now)));
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/auto-stamp-avatar"_q,
		&st::menuIconPhoto,
		tr::lng_extremegram_auto_stamp_avatar(),
		EnhancedSettings::Option::AutoStampAvatar,
		{ u"avatar"_q, u"stamp"_q, u"badge"_q });

#ifdef Q_OS_LINUX
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"extremegram/privacy"_q,
		.title = tr::lng_extremegram_privacy(),
		.keywords = { u"privacy"_q, u"анти-шпион"_q },
	});
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/anti-spy"_q,
		&st::menuIconLock,
		tr::lng_extremegram_privacy_cover(),
		EnhancedSettings::Option::AntiSpy,
		{ u"privacy"_q, u"анти-шпион"_q });
	builder.addDividerText(tr::lng_extremegram_privacy_cover_about());
#else
	if (Platform::ScreenshotProtectionSupported()) {
		builder.addSkip();
		builder.addSubsectionTitle({
			.id = u"extremegram/privacy"_q,
			.title = tr::lng_extremegram_privacy(),
			.keywords = { u"анти-шпион"_q, u"obs"_q, u"discord"_q, u"скриншот"_q },
		});
		BuildExtremeGramToggle(
			builder,
			controller,
			u"extremegram/anti-spy"_q,
			&st::menuIconLock,
			tr::lng_extremegram_anti_spy(),
			EnhancedSettings::Option::AntiSpy,
			{ u"анти-шпион"_q, u"obs"_q, u"discord"_q });
		builder.addButton({
			.id = u"extremegram/anti-spy-apps"_q,
			.title = tr::lng_extremegram_anti_spy_apps(),
			.icon = { &st::menuIconDevices },
			.onClick = [=] {
				Custom::AntiSpy::ShowSettingsBox(
					not_null<Window::SessionController*>(controller));
			},
			.keywords = { u"obs"_q, u"discord"_q, u"sharex"_q, u"bandicam"_q },
		});
		builder.addDividerText(tr::lng_extremegram_anti_spy_about());
	}
#endif

	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"extremegram/bot"_q,
		.title = tr::lng_settings_behavior(),
		.keywords = { u"bot"_q, u"mute"_q, u"stats"_q },
	});
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/bot-mode"_q,
		&st::menuIconBot,
		tr::lng_extremegram_bot_mode(),
		EnhancedSettings::Option::BotMode,
		{ u"bot"_q, u"mute"_q, u"stats"_q });
	builder.addDividerText(tr::lng_extremegram_bot_mode_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/mute-dialog"_q,
		&st::menuIconMute,
		tr::lng_extremegram_mute_dialog(),
		EnhancedSettings::Option::ExtremeMuteDialog,
		{ u"mute"_q, u"restrict"_q, u"reason"_q, u"duration"_q });
	builder.addDividerText(tr::lng_extremegram_mute_dialog_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/markdown-paste"_q,
		&st::menuIconCopy,
		tr::lng_extremegram_markdown_paste(),
		EnhancedSettings::Option::MarkdownPaste,
		{ u"markdown"_q, u"paste"_q, u"formatting"_q });
	builder.addDividerText(tr::lng_extremegram_markdown_paste_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/mention-as-name"_q,
		&st::menuIconUsername,
		tr::lng_extremegram_mention_as_name(),
		EnhancedSettings::Option::MentionAsName,
		{ u"mention"_q, u"username"_q, u"name"_q });
	builder.addDividerText(tr::lng_extremegram_mention_as_name_about());
	builder.addButton({
		.id = u"extremegram/nickname-gradient"_q,
		.title = tr::lng_extremegram_nickname_gradient(),
		.icon = { &st::menuIconChangeColors },
		.onClick = [=] {
			Custom::ShowNicknameGradientBox(
				not_null<Window::SessionController*>(controller));
		},
		.keywords = { u"gradient"_q, u"ник"_q, u"цвет"_q },
	});
	builder.addDividerText(tr::lng_extremegram_nickname_gradient_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/anti-online-spam"_q,
		&st::menuIconAntispam,
		tr::lng_extremegram_anti_online_spam(),
		EnhancedSettings::Option::AntiOnlineSpam,
		{ u"online"_q, u"spam"_q, u"ayu"_q });
	builder.addDividerText(tr::lng_extremegram_anti_online_spam_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/anti-slowmode"_q,
		&st::menuIconTimer,
		tr::lng_extremegram_anti_slowmode(),
		EnhancedSettings::Option::AntiSlowmode,
		{ u"slowmode"_q, u"timer"_q, u"ayu"_q });
	builder.addDividerText(tr::lng_extremegram_anti_slowmode_about());
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/autistic-anti-ayu"_q,
		&st::menuIconStealth,
		tr::lng_extremegram_autistic_anti_ayu(),
		EnhancedSettings::Option::AutisticAntiAyu,
		{ u"ayu"_q, u"extremegram"_q, u"taunt"_q });
	builder.addDividerText(tr::lng_extremegram_autistic_anti_ayu_about());


	builder.addButton({
		.id = u"extremegram/reveal-hidden-chats"_q,
		.title = tr::lng_extremegram_reveal_chats(),
		.icon = { &st::menuIconChats },
		.onClick = [=] {
			const auto count = EnhancedSettings::HiddenChatsCount(
				controller->session());
			EnhancedSettings::RevealHiddenChats(controller->session());
			controller->showToast(count > 0
				? tr::lng_extremegram_revealed(tr::now)
				: tr::lng_extremegram_no_hidden_chats(tr::now));
		},
		.keywords = { u"hidden"_q, u"chats"_q, u"reveal"_q },
	});
	builder.addDividerText(tr::lng_extremegram_reveal_chats_about());

	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"extremegram/plugins"_q,
		.title = tr::lng_extremegram_plugins_section(),
		.keywords = { u"плагины"_q, u"plugins"_q, u"реклама"_q, u"ad"_q },
	});
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/anti-ad"_q,
		&st::menuIconBlock,
		tr::lng_extremegram_anti_ad(),
		EnhancedSettings::Option::AntiAd,
		{ u"реклама"_q, u"ad"_q, u"анти"_q, u"канал"_q });
	builder.scope([&] {
		BuildExtremeGramToggle(
			builder,
			controller,
			u"extremegram/anti-ad-without"_q,
			&st::menuIconPermissions,
			tr::lng_extremegram_anti_ad_without(),
			EnhancedSettings::Option::AntiAdWithout,
			{ u"реклама"_q, u"ad"_q, u"без"_q });
		builder.addSkip();
		builder.addDividerText(tr::lng_extremegram_anti_ad_about());
	}, EnhancedSettings::Watch(EnhancedSettings::Option::AntiAd));
	builder.addButton({
		.id = u"extremegram/plugins-manager"_q,
		.title = tr::lng_extremegram_plugins(),
		.icon = { &st::menuIconSettings },
		.onClick = [=] {
			if (controller) {
				Plugins::ShowManager(
					not_null<Window::SessionController*>(controller));
			}
		},
		.keywords = { u"plugins"_q, u"плагины"_q, u"расширения"_q },
	});
	builder.addSkip();
	builder.addDividerText(tr::lng_extremegram_plugins_manage_about());
}

class ExtremeGram : public Section<ExtremeGram> {
public:
	ExtremeGram(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();
};

const auto kMeta = BuildHelper({
	.id = ExtremeGram::Id(),
	.parentId = MainId(),
	.title = &tr::lng_extremegram_settings,
	.icon = &st::menuIconManage,
}, BuildExtremeGramSection);

const SectionBuildMethod kExtremeGramSection = kMeta.build;

ExtremeGram::ExtremeGram(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> ExtremeGram::title() {
	return TitleWithSettings(u"ExtremeGram"_q);
}

void ExtremeGram::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);

	build(content, kExtremeGramSection);

	Ui::ResizeFitChild(this, content);
}

} // namespace

Type ExtremeGramId() {
	return ExtremeGram::Id();
}

} // namespace Settings
