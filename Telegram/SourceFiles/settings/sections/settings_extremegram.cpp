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
#include "components/chat_tools.h"
#include "mainwindow.h"
#include <QtCore/QTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QMessageBox>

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
	auto box = new QDialog(controller->widget());
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowTitle(u"ExtremeGram · Оформление"_q);
	auto layout = new QVBoxLayout(box);
	auto preview = new QLabel(box);
	preview->setMinimumWidth(360);
	preview->setTextFormat(Qt::RichText);
	layout->addWidget(preview);
	auto form = new QFormLayout();
	layout->addLayout(form);
	auto mode = new QComboBox(box);
	mode->addItems({ tr::lng_extremegram_redesign_classic(tr::now),
		tr::lng_extremegram_redesign_modern(tr::now), tr::lng_extremegram_redesign_ultra(tr::now) });
	form->addRow(u"Стиль"_q, mode);
	auto radius = new QSpinBox(box);
	radius->setRange(0, 28);
	form->addRow(u"Скругление"_q, radius);
	auto gap = new QSpinBox(box);
	gap->setRange(0, 12);
	form->addRow(u"Интервал сообщений"_q, gap);
	auto dense = new QCheckBox(u"Компактный список чатов"_q, box);
	form->addRow(dense);
	auto badge = new QCheckBox(u"Значок перед именем в списке чатов"_q, box);
	badge->setChecked(Core::App().settings().readPref<bool>("extremegram/badge-first"));
	form->addRow(badge);
	auto accent = new QPushButton(box);
	form->addRow(u"Акцент"_q, accent);
	auto motion = new QComboBox(box);
	motion->addItems({ u"Выключены"_q, u"Экономные"_q, u"Сбалансированные"_q, u"Выразительные"_q });
	form->addRow(u"Анимации"_q, motion);
	const auto tokens = Custom::DesignTokensForCurrentMode();
	mode->setCurrentIndex(EnhancedSettings::Get(EnhancedSettings::Option::RedesignMode));
	radius->setValue(tokens.radiusId);
	gap->setValue(tokens.spacing);
	dense->setChecked(tokens.denseChatList);
	accent->setText(tokens.accent.isValid() ? tokens.accent.name() : u"#419fde"_q);
	motion->setCurrentIndex(!EnhancedSettings::Get(EnhancedSettings::Option::SmoothInterfaceAnimations)
		? 0 : Core::App().settings().readPref<bool>("extremegram/reduced") ? 1
		: EnhancedSettings::Get(EnhancedSettings::Option::SmoothMotionBlur) ? 3 : 2);
	const auto refresh = [=] {
		const auto custom = mode->currentIndex() != 0;
		accent->setEnabled(custom);
		radius->setEnabled(custom);
		dense->setEnabled(custom);
		gap->setEnabled(custom);
		const auto modern = mode->currentIndex() == 1;
		const auto ultra = mode->currentIndex() == 2;
		const auto color = QColor(accent->text());
		const auto ink = color.lightness() > 145 ? u"#141414"_q : u"#ffffff"_q;
		accent->setStyleSheet(u"QPushButton {background:%1; color:%2; border-radius:9px; padding:6px;}"_q
			.arg(color.name(), ink));
		auto image = QPixmap(800, 336);
		image.setDevicePixelRatio(2.);
		image.fill(ultra ? QColor(243, 244, 246) : QColor(17, 26, 39));
		auto painter = QPainter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		if (modern) {
			auto light = QLinearGradient(0., 0., 385., 140.);
			light.setColorAt(0., QColor(37, 32, 34));
			light.setColorAt(.55, QColor(67, 105, 117));
			light.setColorAt(1., QColor(182, 135, 110));
			painter.fillRect(QRect(0, 0, 400, 168), light);
		}
		const auto rounding = radius->value() * .65;
		const auto panel = modern ? QColor(34, 41, 54, 140) : QColor(47, 49, 53);
		const auto shape = [&](QRect area, QColor fill) {
			Custom::Frost::by_utf8xbot_81203(painter, area, fill, rounding, modern, ultra);
		};
		const auto left = custom ? 38 : 5;
		if (custom) {
			shape(QRect(5, modern ? 27 : 5, 28, modern ? 114 : 158), panel);
			for (auto i = 0; i != 5; ++i) {
				painter.setBrush(i ? QColor(213, 221, 231) : color);
				painter.setPen(Qt::NoPen);
				painter.drawEllipse(QPoint(19, (modern ? 42 : 22) + i * (modern ? 21 : 30)), 5, 5);
			}
		}
		shape(QRect(left, 5, 171 - left, 158), panel);
		shape(QRect(176, 5, 219, 158), panel);
		shape(QRect(left + 7, 13, 157 - left, 20), QColor(0, 0, 0, 82));
		const auto step = dense->isChecked() ? 23 : 29;
		for (auto i = 0; i != (dense->isChecked() ? 5 : 4); ++i) {
			const auto y = 40 + step * i;
			if (!i) shape(QRect(left + 5, y, 161 - left, step - 1), color);
			painter.setPen(Qt::NoPen);
			painter.setBrush(QColor(193, 212 - i * 18, 188 + i * 13));
			painter.drawEllipse(QPoint(left + 19, y + step / 2), 8, 8);
			painter.fillRect(left + 33, y + step / 2 - 5, 66 - 5 * i, 4, QColor(241, 245, 251));
			painter.fillRect(left + 33, y + step / 2 + 3, 80 - i * 4, 3, QColor(192, 207, 220));
		}
		shape(QRect(182, 11, 207, 26), QColor(255, 255, 255, 30));
		shape(QRect(184, 60 - gap->value(), 158, 28), QColor(64, 78, 91));
		shape(QRect(258, 94, 128, 28), color);
		shape(QRect(183, 132, 175, 24), QColor(0, 0, 0, 87));
		shape(QRect(364, 132, 24, 24), color);
		painter.setPen(Qt::white);
		painter.drawText(193, 29, mode->currentText());
		painter.drawText(194, 79 - gap->value(), u"Встретимся в семь?"_q);
		painter.drawText(193, 149, u"Сообщение"_q);
		painter.setPen(QColor(ink));
		painter.drawText(268, 113, u"Да, до встречи!"_q);
		painter.end();
		preview->setPixmap(image);
	};
	QObject::connect(mode, &QComboBox::currentIndexChanged, box, [=](int value) {
		radius->setValue(value == 1 ? 18 : value == 2 ? 9 : 10);
		gap->setValue(value == 1 ? 3 : 0);
		dense->setChecked(value == 2);
		accent->setText(value == 1 ? u"#4792c4"_q : value == 2 ? u"#6a7381"_q : u"#419fde"_q);
		refresh();
	});
	QObject::connect(radius, &QSpinBox::valueChanged, box, refresh);
	QObject::connect(gap, &QSpinBox::valueChanged, box, refresh);
	QObject::connect(dense, &QCheckBox::toggled, box, refresh);
	QObject::connect(accent, &QPushButton::clicked, box, [=] {
		auto picker = new QColorDialog(QColor(accent->text()), box);
		picker->setAttribute(Qt::WA_DeleteOnClose);
		QObject::connect(picker, &QColorDialog::colorSelected, box, [=](QColor color) {
			accent->setText(color.name());
			refresh();
		});
		picker->open();
	});
	refresh();
	auto profiles = new QComboBox(box);
	profiles->addItems({ u"Профиль 1"_q, u"Профиль 2"_q, u"Профиль 3"_q });
	form->addRow(u"Локальный профиль"_q, profiles);
	auto actions = new QHBoxLayout();
	layout->addLayout(actions);
	const auto key = [=] { return "extremegram/profile/" + std::to_string(profiles->currentIndex()); };
	const auto snapshot = [=] {
		return QJsonDocument(QJsonObject{
			{ u"mode"_q, mode->currentIndex() }, { u"radius"_q, radius->value() },
			{ u"badgeFirst"_q, badge->isChecked() }, { u"gap"_q, gap->value() }, { u"dense"_q, dense->isChecked() },
			{ u"accent"_q, accent->text() }, { u"motion"_q, motion->currentIndex() }
		}).toJson(QJsonDocument::Compact);
	};
	for (auto i = 0; i != 4; ++i) {
		auto button = new QPushButton(QStringList{ u"Записать"_q, u"Загрузить"_q, u"Экспорт"_q, u"Сброс"_q }[i], box);
		actions->addWidget(button);
		QObject::connect(button, &QPushButton::clicked, box, [=] {
			if (!i) {
				Core::App().settings().writePref<QByteArray>(key(), snapshot());
				Local::writeSettings();
			} else if (i == 1) {
				const auto profile = QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(key())).object();
				if (profile.isEmpty()) {
					QMessageBox::information(box, u"ExtremeGram"_q, u"Этот профиль пока пуст."_q);
					return;
				}
				mode->setCurrentIndex(profile.value(u"mode"_q).toInt());
				radius->setValue(profile.value(u"radius"_q).toInt());
				gap->setValue(profile.value(u"gap"_q).toInt());
				badge->setChecked(profile.value(u"badgeFirst"_q).toBool());
				dense->setChecked(profile.value(u"dense"_q).toBool());
				accent->setText(QColor(profile.value(u"accent"_q).toString()).name());
				motion->setCurrentIndex(profile.value(u"motion"_q).toInt());
				refresh();
			} else if (i == 2) {
				QApplication::clipboard()->setText(QString::fromUtf8(snapshot()));
				button->setText(u"Скопировано"_q);
			} else {
				if (QMessageBox::question(box, u"Сброс оформления"_q,
					u"Вернуть классический стиль, исходный акцент, обычный список чатов, значок после имени и сбалансированные анимации?"_q)
					!= QMessageBox::Yes) return;
				mode->setCurrentIndex(0);
				badge->setChecked(false);
				motion->setCurrentIndex(2);
			}
		});
	}
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, box);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::rejected, box, &QDialog::reject);
	const auto weak = base::make_weak(controller);
	QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, box, [=] {
		const auto live = weak.get();
		if (!live) return;
		auto &settings = Core::App().settings();
		settings.writePref<bool>("extremegram/badge-first", badge->isChecked());
		settings.writePref<int>("extremegram/radius", radius->value());
		settings.writePref<int>("extremegram/spacing", gap->value());
		settings.writePref<bool>("extremegram/dense", dense->isChecked());
		settings.writePref<QByteArray>("extremegram/accent", accent->text().toUtf8());
		settings.writePref<bool>("extremegram/reduced", motion->currentIndex() == 1);
		EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::SmoothInterfaceAnimations, motion->currentIndex() != 0);
		EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::SmoothMotionBlur, motion->currentIndex() == 3);
		const auto value = mode->currentIndex();
		box->accept();
		if (value == EnhancedSettings::Get(EnhancedSettings::Option::RedesignMode)) {
			Custom::ApplyRedesignDesign(live);
		} else {
			EnhancedSettings::ApplyOption(live, EnhancedSettings::Option::RedesignMode, value);
		}
	});
	box->open();
}

void by_utf8xbot_98416(not_null<Window::SessionController*> controller) {
	using namespace EnhancedSettings;
	auto box = new QDialog(controller->widget());
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowTitle(u"ExtremeGram · Центр настроек"_q);
	box->resize(480, 520);
	auto layout = new QVBoxLayout(box);
	auto search = new QLineEdit(box);
	search->setPlaceholderText(u"Название или ключ настройки"_q);
	layout->addWidget(search);
	auto category = new QComboBox(box);
	category->addItems({ u"Все переключатели"_q, u"Закреплённые"_q, u"Недавно изменённые"_q });
	layout->addWidget(category);
	auto list = new QListWidget(box);
	layout->addWidget(list);
	auto pin = new QPushButton(u"Закрепить / открепить"_q, box);
	layout->addWidget(pin);
	const auto weak = base::make_weak(controller);
	const auto prefs = std::make_shared<QSettings>(
		cWorkingDir() + u"tdata/extremegram/interface.ini"_q, QSettings::IniFormat);
	const auto refresh = [=] {
		list->clear();
		const auto filter = category->currentIndex();
		const auto keys = prefs->value(filter == 2 ? u"recent"_q : u"pins"_q).toStringList();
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
			if (!terms.contains(search->text().trimmed(), Qt::CaseInsensitive)) continue;
			const auto text = title + (std::get<bool>(GetValue(desc.id)) ? u"   ·   Вкл"_q : u"   ·   Выкл"_q)
				+ (desc.restartRequired ? u"   ·   Перезапуск"_q : QString());
			auto row = new QListWidgetItem(text);
			row->setData(Qt::UserRole, int(desc.id));
			list->insertItem(filter ? std::min(int(keys.indexOf(key)), list->count()) : list->count(), row);
		}
	};
	QObject::connect(search, &QLineEdit::textChanged, box, refresh);
	QObject::connect(category, &QComboBox::currentIndexChanged, box, refresh);
	QObject::connect(pin, &QPushButton::clicked, box, [=] {
		if (!list->currentItem()) return;
		const auto key = StorageKey(OptionId(list->currentItem()->data(Qt::UserRole).toInt()));
		auto pins = prefs->value(u"pins"_q).toStringList();
		if (!pins.removeAll(key)) pins.prepend(key);
		prefs->setValue(u"pins"_q, pins);
		category->setCurrentIndex(1);
		refresh();
	});
	QObject::connect(list, &QListWidget::itemActivated, box, [=](QListWidgetItem *row) {
		const auto live = weak.get();
		if (!live) return;
		const auto id = OptionId(row->data(Qt::UserRole).toInt());
		const auto value = !std::get<bool>(GetValue(id));
		ApplyOption(live, id, StoredValue(value));
		QTimer::singleShot(0, box, refresh);
	});
	refresh();
	box->open();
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
		.icon = { &st::menuIconManage },
		.keywords = { u"расширенные"_q, u"yurigram"_q },
	});
	builder.addSectionButton({
		.title = rpl::single(u"AutismGram"_q),
		.targetSection = AutisticId(),
		.icon = { &st::menuIconManage },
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
