#pragma once

#include "base/event_filter.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include <algorithm>
#include <crl/crl_on_main.h>
#include <QtCore/QEvent>

namespace Custom::Inline {

using Panel = not_null<Ui::GenericBox*>;
using List = not_null<Ui::VerticalLayout*>;

inline void by_utf8xbot_83603(Panel box, QString title) {
	box->setTitle(rpl::single(std::move(title)));
	const auto outer = box->getDelegate()->outerContainer();
	const auto width = [=] {
		const auto available = outer ? outer->width() : st::boxWidth;
		return std::clamp(available - style::ConvertScale(16),
			style::ConvertScale(280), int(st::boxWideWidth));
	};
	box->setWidth(width());
	if (outer && outer.data() != box->parentWidget()) {
		base::install_event_filter(outer.data(), [=](not_null<QEvent*> event) {
			if (event->type() == QEvent::Resize && box->width() != width()) {
				crl::on_main(box, [=] {
					const auto target = width();
					if (!outer || target == box->width()) return;
					box->setWidth(target);
					const auto layout = box->verticalLayout();
					layout->resizeToWidth(target);
					box->getDelegate()->setDimensions(target,
						std::min(layout->heightNoMargins(), int(st::boxMaxListHeight)), true);
					if (const auto layer = dynamic_cast<Ui::LayerWidget*>(box->parentWidget())) {
						layer->parentResized();
					}
				});
			}
			return base::EventFilterResult::Continue;
		}, box->lifetime());
	}
	box->setMaxHeight(st::boxMaxListHeight);
}

inline void by_utf8xbot_83604(List list, QString title, const style::icon *icon,
		Fn<void()> callback) {
	const auto row = Settings::AddButtonWithIcon(list, rpl::single(std::move(title)),
		icon ? st::settingsButton : st::settingsButtonNoIcon, { icon });
	row->setAllowTextLines(2);
	row->setClickedCallback(std::move(callback));
}

inline void by_utf8xbot_83605(List list, QString text) {
	if (text.isEmpty()) return;
	const auto label = list->add(object_ptr<Ui::FlatLabel>(
		list, text, st::boxDividerLabel), st::boxRowPadding);
	label->setBreakEverywhere(true);
	label->setSelectable(true);
}

inline Ui::InputField *by_utf8xbot_83606(Panel box, QString title, QString initial = {}) {
	return box->addRow(object_ptr<Ui::InputField>(box,
		st::defaultInputField, rpl::single(std::move(title)), initial));
}

inline void by_utf8xbot_83607(Panel box, QString title, QStringList names,
		rpl::variable<int> *index, Fn<void(Panel)> opened = {}) {
	const auto button = Settings::AddButtonWithLabel(box->verticalLayout(),
		rpl::single(title), index->value() | rpl::map([=](int value) {
			return names.value(value);
		}), st::settingsButtonNoIcon);
	button->setAllowTextLines(2);
	button->setClickedCallback([=] {
		box->getDelegate()->show(Box([=](Panel options) {
			by_utf8xbot_83603(options, title);
			if (opened) opened(options);
			for (auto i = 0; i != names.size(); ++i) {
				const auto item = Settings::AddButtonWithIcon(options->verticalLayout(),
					rpl::single(names.at(i)), st::settingsButtonNoIcon);
				if (index->current() == i) {
					item->setColorOverride(st::windowActiveTextFg->c);
					options->setInitScrollCallback([=] { options->scrollToWidget(item); });
				}
				item->setClickedCallback(crl::guard(button, [=] {
					*index = i;
					options->closeBox();
				}));
			}
			options->addButton(tr::lng_cancel(), [=] { options->closeBox(); });
		}));
	});
}

inline void by_utf8xbot_83608(Panel box, QString title, rpl::variable<bool> *value) {
	const auto button = Settings::AddButtonWithIcon(box->verticalLayout(),
		rpl::single(std::move(title)), st::settingsButtonNoIcon);
	button->setAllowTextLines(2);
	button->toggleOn(value->value());
	button->toggledChanges() | rpl::on_next([=](bool on) {
		*value = on;
	}, button->lifetime());
}

inline void by_utf8xbot_83609(Panel box, QString title, QString body,
		QString action, Fn<void()> confirmed) {
	box->getDelegate()->show(Box([=](Panel confirm) {
		by_utf8xbot_83603(confirm, title);
		by_utf8xbot_83605(confirm->verticalLayout(), body);
		confirm->addButton(rpl::single(action), crl::guard(box, [=] {
			confirm->closeBox();
			confirmed();
		}));
		confirm->addButton(tr::lng_cancel(), [=] { confirm->closeBox(); });
	}));
}

}
