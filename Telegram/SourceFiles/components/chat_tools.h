#pragma once

#include "core/application.h"
#include "core/core_settings.h"
#include "storage/localstorage.h"
#include "settings.h"
#include <QtCore/QSettings>
#include "components/interface_box.h"

namespace Custom {

inline std::string by_utf8xbot_74015(uint64 account, uint64 peer) {
	return "extremegram/chat/" + std::to_string(account) + "/" + std::to_string(peer);
}

inline void by_utf8xbot_87214(
		Inline::Panel box,
		uint64 account,
		uint64 peer,
		Fn<void(QString)> insert) {
	const auto key = by_utf8xbot_74015(account, peer);
	const auto templates = by_utf8xbot_74015(account, 0) + "/templates";
	const auto reactions = u"favorites/%1"_q.arg(account);
	const auto local = reactions + u"/chat/%1"_q.arg(peer);
	auto &settings = Core::App().settings();
	using namespace Inline;
	by_utf8xbot_83603(box, u"Быстрые действия"_q);
	const auto search = by_utf8xbot_83606(box, u"Поиск действия или шаблона"_q);
	const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
	const auto input = [=](QString placeholder, QString value) {
		const auto field = box->addRow(object_ptr<Ui::InputField>(box,
			st::defaultInputField, Ui::InputField::Mode::MultiLine,
			rpl::single(std::move(placeholder)), value));
		field->setMaxHeight(style::ConvertScale(120));
		return field;
	};
	const auto note = input(u"Личная заметка к чату"_q,
		QString::fromUtf8(settings.readPref<QByteArray>(key + "/note")));
	const auto replies = input(u"Один быстрый ответ на строку"_q,
		QString::fromUtf8(settings.readPref<QByteArray>(templates)));
	const auto labels = QStringList{ u"Без метки"_q, u"Коралловая"_q, u"Зелёная"_q, u"Синяя"_q, u"Фиолетовая"_q };
	const auto color = box->lifetime().make_state<rpl::variable<int>>(
		std::clamp(settings.readPref<int>(key + "/color"), 0, 4));
	by_utf8xbot_83607(box, u"Цветовая метка"_q, labels, color);
	auto prefs = QSettings(cWorkingDir() + u"tdata/reactions.ini"_q, QSettings::IniFormat);
	const auto personal = box->lifetime().make_state<rpl::variable<bool>>(prefs.contains(local));
	by_utf8xbot_83608(box, u"Отдельные реакции для чата"_q, personal);
	const auto originalNote = note->getLastText();
	const auto originalReplies = replies->getLastText();
	const auto originalColor = color->current();
	const auto originalPersonal = personal->current();
	const auto first = box->lifetime().make_state<Fn<void()>>();
	const auto filter = [=] {
		rows->clear();
		*first = nullptr;
		const auto query = search->getLastText().trimmed();
		const auto add = [&](QString title, Fn<void()> action) {
			if (!title.contains(query, Qt::CaseInsensitive)) return;
			if (!*first) *first = action;
			by_utf8xbot_83604(rows, title, nullptr, std::move(action));
		};
		if (!query.isEmpty()) {
			add(u"Заметка к чату"_q, [=] { box->scrollToWidget(note); note->setFocus(); });
			add(u"Редактировать шаблоны"_q, [=] { box->scrollToWidget(replies); replies->setFocus(); });
			add(u"Цветовая метка"_q, [=] { *color = (color->current() + 1) % int(labels.size()); });
			add(u"Избранные реакции"_q, [=] { *personal = !personal->current(); });
		}
		for (const auto &line : replies->getLastText().split(QChar(10), Qt::SkipEmptyParts)) {
			add(line, [=] {
				insert(line);
				if (note->getLastText() == originalNote && replies->getLastText() == originalReplies
					&& color->current() == originalColor && personal->current() == originalPersonal) {
					box->closeBox();
				} else {
					box->showToast(u"Ответ вставлен. Сохраните изменения перед выходом."_q);
				}
			});
		}
	};
	filter();
	search->changes() | rpl::on_next(filter, search->lifetime());
	replies->changes() | rpl::on_next(filter, replies->lifetime());
	search->submits() | rpl::on_next([=] {
		if (const auto action = *first) action();
	}, search->lifetime());
	box->setFocusCallback([=] { search->setFocusFast(); });
	box->addButton(tr::lng_settings_save(), [=] {
		auto &prefs = Core::App().settings();
		prefs.writePref<QByteArray>(key + "/note", note->getLastText().toUtf8());
		prefs.writePref<QByteArray>(templates, replies->getLastText().toUtf8());
		prefs.writePref<int>(key + "/color", color->current());
		Local::writeSettings();
		auto pins = QSettings(cWorkingDir() + u"tdata/reactions.ini"_q, QSettings::IniFormat);
		if (!personal->current()) pins.remove(local);
		else if (!pins.contains(local)) pins.setValue(local, pins.value(reactions).toStringList());
		box->window()->update();
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

}
