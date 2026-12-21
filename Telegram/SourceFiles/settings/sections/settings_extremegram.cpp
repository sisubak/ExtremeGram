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
#include "settings/sections/settings_autistic.h"
#include "settings/sections/settings_enhanced.h"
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
#include <limits>
#include "custom/redesign.h"
#include "custom/components/frost.h"
#include "ui/abstract_button.h"
#include "components/interface_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "settings.h"
#include "storage/localstorage.h"
#include <QtCore/QSettings>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>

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
			std::numeric_limits<int>::max());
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
				: std::clamp(text.toInt(), 1000, std::numeric_limits<int>::max());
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

void by_utf8xbot_64032(not_null<Window::SessionController*> controller) {
	using namespace Custom::Inline;
	const auto weak = base::make_weak(controller);
	controller->uiShow()->show(Box([=](Panel box) {
		by_utf8xbot_83603(box, tr::lng_extremegram_redesign(tr::now));
		const auto design = Custom::DesignTokensForCurrentMode();
		const auto names = QStringList{ tr::lng_extremegram_redesign_classic(tr::now),
			tr::lng_extremegram_redesign_modern(tr::now), tr::lng_extremegram_redesign_ultra(tr::now) };
		const auto integer = [=](int value) {
			return box->lifetime().make_state<rpl::variable<int>>(value);
		};
		const auto mode = integer(std::clamp(EnhancedSettings::Get(EnhancedSettings::Option::RedesignMode), 0, 2));
		const auto radius = integer(design.radiusId);
		const auto gap = integer(design.spacing);
		const auto dense = box->lifetime().make_state<rpl::variable<bool>>(design.denseChatList);
		const auto badge = box->lifetime().make_state<rpl::variable<bool>>(
			Core::App().settings().readPref<bool>("extremegram/badge-first"));
		const auto motion = integer(!EnhancedSettings::Get(EnhancedSettings::Option::SmoothInterfaceAnimations)
			? 0 : Core::App().settings().readPref<bool>("extremegram/reduced") ? 1
			: EnhancedSettings::Get(EnhancedSettings::Option::SmoothMotionBlur) ? 3 : 2);
		const auto preview = box->addRow(object_ptr<Ui::FixedHeightWidget>(
			box, style::ConvertScale(160)));
		by_utf8xbot_83607(box, u"Стиль"_q, names, mode);
		by_utf8xbot_83607(box, u"Анимации"_q, { u"Выключены"_q, u"Экономные"_q,
			u"Сбалансированные"_q, u"Выразительные"_q }, motion);
		const auto pixels = [](int limit) {
			auto labels = QStringList();
			for (auto i = 0; i <= limit; ++i) labels.push_back(u"%1 px"_q.arg(i));
			return labels;
		};
		by_utf8xbot_83607(box, u"Скругление"_q, pixels(28), radius);
		by_utf8xbot_83607(box, u"Интервал сообщений"_q, pixels(12), gap);
		by_utf8xbot_83608(box, u"Компактный список чатов"_q, dense);
		by_utf8xbot_83608(box, u"Значок перед именем"_q, badge);
		const auto accent = by_utf8xbot_83606(box, u"Акцент, например #4792C4"_q,
			design.accent.isValid() ? design.accent.name() : u"#419fde"_q);
		accent->setMaxLength(7);
		const auto swatches = box->addRow(object_ptr<Ui::FixedHeightWidget>(
			box, style::ConvertScale(42)));
		const auto colors = QStringList{ u"#4792c4"_q, u"#6a7381"_q, u"#8071db"_q,
			u"#c06188"_q, u"#bf7438"_q, u"#259781"_q, u"#518a49"_q };
		for (auto i = 0; i != colors.size(); ++i) {
			const auto button = Ui::CreateChild<Ui::AbstractButton>(swatches);
			button->setCursor(Qt::PointingHandCursor);
			button->setAccessibleName(colors.at(i));
			swatches->widthValue() | rpl::on_next([=](int width) {
				const auto cell = width / int(colors.size());
				button->setGeometry(i * cell, 0, cell, swatches->height());
			}, button->lifetime());
			button->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(button);
				p.setRenderHint(QPainter::Antialiasing);
				const auto chosen = QColor(accent->getLastText()) == QColor(colors.at(i));
				const auto size = std::min(button->width(), button->height()) / 3;
				p.setBrush(QColor(colors.at(i)));
				p.setPen(Qt::NoPen);
				p.drawEllipse(button->rect().center(), size, size);
				if (chosen) {
					p.setBrush(Qt::NoBrush);
					p.setPen(QPen(st::windowFg->c, style::ConvertScale(2)));
					p.drawEllipse(button->rect().center(), size + 3, size + 3);
				}
			}, button->lifetime());
			button->setClickedCallback([=] { accent->setText(colors.at(i)); });
		}
		mode->changes() | rpl::on_next([=](int value) {
			*radius = value == 1 ? 18 : value == 2 ? 9 : 10;
			*gap = value == 1 ? 3 : 0;
			*dense = value == 2;
			accent->setText(value == 1 ? u"#4792c4"_q : value == 2 ? u"#6a7381"_q : u"#419fde"_q);
		}, box->lifetime());
		rpl::merge(mode->changes() | rpl::to_empty, radius->changes() | rpl::to_empty,
			gap->changes() | rpl::to_empty, dense->changes() | rpl::to_empty,
			accent->changes() | rpl::to_empty) | rpl::on_next([=] {
			preview->update();
			swatches->update();
		}, box->lifetime());
		preview->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(preview);
			p.setRenderHint(QPainter::Antialiasing);
			const auto w = preview->width();
			const auto h = preview->height();
			if (w <= 0 || h <= 0) return;
			const auto modern = mode->current() == 1;
			const auto ultra = mode->current() == 2;
			const auto accentColor = QColor(accent->getLastText());
			const auto color = accentColor.isValid() ? accentColor : st::windowActiveTextFg->c;
			const auto inset = style::ConvertScale(modern ? 7 : ultra ? 4 : 0);
			const auto r = style::ConvertScale(radius->current()) * .7;
			const auto base = st::windowBg->c;
			const auto ink = st::windowFg->c;
			const auto left = (w >= style::ConvertScale(315)) ? w / 3 : 0;
			p.fillRect(preview->rect(), ultra ? ink : st::windowBgOver->c);
			if (left) {
				p.setBrush(mode->current() ? Custom::Frost::by_utf8xbot_83601(left, base, color, ultra) : QBrush(base));
				p.setPen(Qt::NoPen);
				p.drawRoundedRect(QRect(inset, inset, left - inset, h - 2 * inset), r, r);
				const auto count = dense->current() ? 5 : 4;
				const auto step = (h - 2 * inset) / count;
				for (auto i = 0; i < count; ++i) {
					const auto y = inset + i * step + step / 2;
					const auto x = inset + step / 2;
					p.setBrush(i ? st::windowSubTextFg->c : color);
					p.drawEllipse(QPoint(x, y), step / 4, step / 4);
					p.fillRect(inset + step, y - 4, left - inset - step - 12, 3, ink);
					p.fillRect(inset + step, y + 3, left - inset - step - 22, 2, color);
				}
			}
			const auto chat = QRect(left + inset, inset, w - left - 2 * inset, h - 2 * inset);
			p.setBrush(base);
			p.setPen(Qt::NoPen);
			p.drawRoundedRect(chat, r, r);
			p.setPen(ink);
			p.drawText(chat.adjusted(10, 0, -6, 0).topLeft() + QPoint(0, p.fontMetrics().height() + 2), names.at(mode->current()));
			const auto line = std::min(h / 5, p.fontMetrics().height() + 10);
			const auto message = [&](QString text, int y, bool out) {
				const auto size = std::min(chat.width() - 18, p.fontMetrics().horizontalAdvance(text) + 22);
				const auto bounds = QRect(out ? chat.right() - size - 7 : chat.left() + 8, y, size, line);
				Custom::Frost::by_utf8xbot_83602(p, bounds, out ? color : st::windowBgOver->c,
					color, int(r), out, ultra);
				p.setPen(out ? QColor(color.lightness() < 150 ? Qt::white : Qt::black) : ink);
				p.drawText(bounds, Qt::AlignCenter, p.fontMetrics().elidedText(text, Qt::ElideRight, size - 12));
			};
			message(u"Встретимся в семь?"_q, h / 2 - line - gap->current() / 2, false);
			message(u"Да, до встречи!"_q, h / 2 + 3 + gap->current() / 2, true);
			p.setBrush(st::windowBgOver->c);
			p.setPen(Qt::NoPen);
			p.drawRoundedRect(chat.adjusted(7, chat.height() - line, -7, -5), r, r);
		}, preview->lifetime());
		const auto profiles = integer(0);
		by_utf8xbot_83607(box, u"Локальный профиль"_q,
			{ u"Профиль 1"_q, u"Профиль 2"_q, u"Профиль 3"_q }, profiles);
		const auto key = [=] { return "extremegram/profile/" + std::to_string(profiles->current()); };
		const auto snapshot = [=] {
			return QJsonDocument(QJsonObject{
				{ u"mode"_q, mode->current() }, { u"radius"_q, radius->current() },
				{ u"badgeFirst"_q, badge->current() }, { u"gap"_q, gap->current() },
				{ u"dense"_q, dense->current() }, { u"accent"_q, accent->getLastText() },
				{ u"motion"_q, motion->current() }
			}).toJson(QJsonDocument::Compact);
		};
		const auto list = box->verticalLayout();
		by_utf8xbot_83604(list, u"Записать профиль"_q, &st::menuIconSavedMessages, [=] {
			Core::App().settings().writePref<QByteArray>(key(), snapshot());
			Local::writeSettings();
			box->showToast(u"Профиль сохранён"_q);
		});
		by_utf8xbot_83604(list, u"Загрузить профиль"_q, &st::menuIconDownload, [=] {
			const auto profile = QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(key())).object();
			if (profile.isEmpty()) {
				box->showToast(u"Этот профиль пока пуст."_q);
				return;
			}
			*mode = std::clamp(profile.value(u"mode"_q).toInt(), 0, 2);
			*radius = std::clamp(profile.value(u"radius"_q).toInt(), 0, 28);
			*gap = std::clamp(profile.value(u"gap"_q).toInt(), 0, 12);
			*badge = profile.value(u"badgeFirst"_q).toBool();
			*dense = profile.value(u"dense"_q).toBool();
			accent->setText(profile.value(u"accent"_q).toString());
			*motion = std::clamp(profile.value(u"motion"_q).toInt(), 0, 3);
		});
		by_utf8xbot_83604(list, u"Скопировать профиль"_q, &st::menuIconCopy, [=] {
			QApplication::clipboard()->setText(QString::fromUtf8(snapshot()));
			box->showToast(u"Профиль скопирован"_q);
		});
		by_utf8xbot_83604(list, u"Сбросить оформление"_q, &st::menuIconRestore, [=] {
			by_utf8xbot_83609(box, u"Сброс оформления"_q, u"Вернуть классический стиль и сбалансированные анимации?"_q,
				u"Сбросить"_q, [=] {
					mode->force_assign(0);
					*badge = false;
					*motion = 2;
				});
		});
		box->addButton(rpl::single(u"Применить"_q), [=] {
			const auto live = weak.get();
			if (!live) return;
			const auto color = QColor(accent->getLastText());
			if (!color.isValid()) {
				accent->showError();
				return;
			}
			auto &settings = Core::App().settings();
			settings.writePref<bool>("extremegram/badge-first", badge->current());
			settings.writePref<int>("extremegram/radius", radius->current());
			settings.writePref<int>("extremegram/spacing", gap->current());
			settings.writePref<bool>("extremegram/dense", dense->current());
			settings.writePref<QByteArray>("extremegram/accent", color.name().toUtf8());
			settings.writePref<bool>("extremegram/reduced", motion->current() == 1);
			EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::SmoothInterfaceAnimations, motion->current() != 0);
			EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::SmoothMotionBlur, motion->current() == 3);
			const auto value = mode->current();
			box->closeBox();
			if (value == EnhancedSettings::Get(EnhancedSettings::Option::RedesignMode)) {
				Custom::ApplyRedesignDesign(live);
			} else {
				EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::RedesignMode, value);
			}
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void by_utf8xbot_98416(not_null<Window::SessionController*> controller) {
	using namespace EnhancedSettings;
	using namespace Custom::Inline;
	const auto weak = base::make_weak(controller);
	controller->uiShow()->show(Box([=](Panel box) {
		by_utf8xbot_83603(box, u"Центр настроек"_q);
		const auto search = by_utf8xbot_83606(box, u"Название или ключ настройки"_q);
		const auto category = box->lifetime().make_state<rpl::variable<int>>(0);
		const auto editing = box->lifetime().make_state<rpl::variable<bool>>(false);
		by_utf8xbot_83607(box, u"Раздел"_q, { u"Все переключатели"_q,
			u"Закреплённые"_q, u"Недавно изменённые"_q }, category);
		by_utf8xbot_83608(box, u"Редактировать избранное"_q, editing);
		const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		const auto prefs = std::make_shared<QSettings>(
			cWorkingDir() + u"tdata/extremegram/interface.ini"_q, QSettings::IniFormat);
		const auto refresh = [=] {
			rows->clear();
			const auto filter = category->current();
			const auto pins = prefs->value(u"pins"_q).toStringList();
			const auto keys = filter == 2 ? prefs->value(u"recent"_q).toStringList() : pins;
			auto matches = std::vector<std::pair<OptionId, QString>>();
			for (const auto &desc : Descriptors()) {
				if (!desc.title || !std::holds_alternative<bool>(desc.defaultValue)) continue;
				if (desc.id == Option::SmoothMotionBlur.id && !Get(Option::SmoothInterfaceAnimations)) continue;
				if (desc.id == Option::AntiAdWithout.id && !Get(Option::AntiAd)) continue;
#ifndef Q_OS_LINUX
				if (desc.id == Option::AntiSpy.id && !Platform::ScreenshotProtectionSupported()) continue;
#endif
				const auto key = StorageKey(desc.id);
				auto title = OptionTitle(desc.id);
#ifdef Q_OS_LINUX
				if (desc.id == Option::AntiSpy.id) title = tr::lng_extremegram_privacy_cover(tr::now);
#endif
				if (filter && !keys.contains(key)) continue;
				auto terms = title + u" "_q + key;
				if (desc.id == Option::AntiSpy.id) terms += u" защита экран слежка приватность"_q;
				if (desc.id == Option::MarkdownPaste.id) terms += u" вставка форматирование статья"_q;
				if (desc.id == Option::SmoothInterfaceAnimations.id) terms += u" движение плавность эффекты"_q;
				if (!terms.contains(search->getLastText().trimmed(), Qt::CaseInsensitive)) continue;
				matches.emplace_back(desc.id, title + (desc.restartRequired ? u" · Перезапуск"_q : QString()));
			}
			if (filter) {
				std::stable_sort(matches.begin(), matches.end(), [&](const auto &a, const auto &b) {
					return keys.indexOf(StorageKey(a.first)) < keys.indexOf(StorageKey(b.first));
				});
			}
			if (matches.empty()) by_utf8xbot_83605(rows, u"Нет подходящих настроек."_q);
			for (const auto &match : matches) {
				const auto id = match.first;
				const auto key = StorageKey(id);
				const auto pinMode = editing->current();
				const auto current = pinMode ? pins.contains(key) : std::get<bool>(GetValue(id));
				const auto row = Settings::AddButtonWithIcon(rows, rpl::single(match.second),
					st::settingsButtonNoIcon);
				row->setAllowTextLines(2);
				row->toggleOn(rpl::single(current));
				row->toggledChanges() | rpl::on_next([=](bool enabled) {
					if (pinMode) {
						auto updated = prefs->value(u"pins"_q).toStringList();
						updated.removeAll(key);
						if (enabled) updated.prepend(key);
						prefs->setValue(u"pins"_q, updated);
					} else if (const auto live = weak.get()) {
						ApplyOption(live, id, StoredValue(enabled));
					}
					crl::on_main(box, [=] { category->force_assign(category->current()); });
				}, row->lifetime());
			}
		};
		rpl::merge(category->changes() | rpl::to_empty, editing->changes() | rpl::to_empty,
			search->changes() | rpl::to_empty) | rpl::on_next(refresh, box->lifetime());
		refresh();
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
	}));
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
		.id = u"extremegram/center"_q,
		.title = rpl::single(u"Центр настроек · Поиск и избранное"_q),
		.icon = { &st::menuIconSettings },
		.onClick = [=] { if (controller) by_utf8xbot_98416(controller); },
		.keywords = { u"поиск"_q, u"избранное"_q, u"недавние"_q },
	});
	builder.addSectionButton({
		.title = rpl::single(u"Yurigram"_q),
		.targetSection = EnhancedId(),
		.icon = { &st::menuIconCustomize },
		.keywords = { u"расширенные"_q, u"yurigram"_q },
	});
	builder.addSectionButton({
		.title = rpl::single(u"AutismGram"_q),
		.targetSection = AutisticId(),
		.icon = { &st::menuIconReactions },
		.keywords = { u"autismgram"_q, u"режим"_q },
	});
	builder.addDividerText(rpl::single(u"Ctrl+Shift+K в чате открывает шаблоны, заметки, метки и настройки реакций."_q));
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
			by_utf8xbot_64032(controller);
		},
		.keywords = { u"redesign"_q, u"design"_q, u"theme"_q, u"colors"_q, u"цвет"_q, u"темы"_q, u"вид"_q, u"профили"_q, u"анимации"_q },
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
		{ u"animation"_q, u"blur"_q, u"motion"_q },
		EnhancedSettings::Watch(EnhancedSettings::Option::SmoothInterfaceAnimations));
	BuildExtremeGramToggle(
		builder,
		controller,
		u"extremegram/online-spam"_q,
		&st::menuIconWhenOnline,
		tr::lng_settings_online_spam(),
		EnhancedSettings::Option::OnlineSpam,
		{ u"online"_q, u"status"_q });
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
	.icon = &st::menuIconPalette,
}, BuildExtremeGramSection);

const SectionBuildMethod kExtremeGramSection = kMeta.build;

ExtremeGram::ExtremeGram(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> ExtremeGram::title() {
	return rpl::single(u"ExtremeGram"_q);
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
