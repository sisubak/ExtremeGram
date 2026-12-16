#pragma once

#include "core/application.h"
#include "core/core_settings.h"
#include "storage/localstorage.h"
#include "settings.h"
#include <QtCore/QSettings>
#include <QtGui/QShortcut>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

namespace Custom {

inline std::string by_utf8xbot_74015(uint64 account, uint64 peer) {
	return "extremegram/chat/" + std::to_string(account) + "/" + std::to_string(peer);
}

inline void by_utf8xbot_87214(
		QWidget *parent,
		uint64 account,
		uint64 peer,
		Fn<void(QString)> insert) {
	const auto key = by_utf8xbot_74015(account, peer);
	const auto templates = by_utf8xbot_74015(account, 0) + "/templates";
	const auto reactions = u"favorites/%1"_q.arg(account);
	const auto local = reactions + u"/chat/%1"_q.arg(peer);
	auto &settings = Core::App().settings();
	auto box = new QDialog(parent);
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowTitle(u"ExtremeGram · Быстрые действия"_q);
	box->resize(460, 530);
	auto layout = new QVBoxLayout(box);
	auto search = new QLineEdit(box);
	search->setPlaceholderText(u"Поиск действия или шаблона"_q);
	layout->addWidget(search);
	auto list = new QListWidget(box);
	layout->addWidget(list);
	auto note = new QPlainTextEdit(box);
	note->setPlaceholderText(u"Личная заметка к чату"_q);
	note->setPlainText(QString::fromUtf8(settings.readPref<QByteArray>(key + "/note")));
	auto replies = new QPlainTextEdit(box);
	replies->setPlaceholderText(u"Один быстрый ответ на строку"_q);
	replies->setPlainText(QString::fromUtf8(settings.readPref<QByteArray>(templates)));
	auto color = new QComboBox(box);
	color->addItems({ u"Без метки"_q, u"Коралловая"_q, u"Зелёная"_q, u"Синяя"_q, u"Фиолетовая"_q });
	color->setCurrentIndex(std::clamp(settings.readPref<int>(key + "/color"), 0, 4));
	auto personal = new QCheckBox(u"Отдельное избранное реакций для чата"_q, box);
	auto prefs = QSettings(cWorkingDir() + u"tdata/reactions.ini"_q, QSettings::IniFormat);
	personal->setChecked(prefs.contains(local));
	layout->addWidget(note);
	layout->addWidget(replies);
	layout->addWidget(color);
	layout->addWidget(personal);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, box);
	layout->addWidget(buttons);
	const auto filter = [=] {
		list->clear();
		const auto query = search->text().trimmed();
		const auto actions = QStringList{ u"Заметка к чату"_q, u"Редактировать шаблоны"_q,
			u"Цветовая метка"_q, u"Избранные реакции"_q };
		for (auto i = 0; i < actions.size(); ++i) {
			if (actions[i].contains(query, Qt::CaseInsensitive)) {
				auto row = new QListWidgetItem(actions[i], list);
				row->setData(Qt::UserRole, i + 1);
			}
		}
		for (const auto &line : replies->toPlainText().split(QChar(10), Qt::SkipEmptyParts)) {
			if (line.contains(query, Qt::CaseInsensitive)) list->addItem(line);
		}
		list->setCurrentRow(0);
	};
	filter();
	QObject::connect(search, &QLineEdit::textChanged, box, filter);
	QObject::connect(replies, &QPlainTextEdit::textChanged, box, filter);
	const auto activate = [=](QListWidgetItem *row) {
		if (!row) return;
		switch (row->data(Qt::UserRole).toInt()) {
		case 1: note->setFocus(); break;
		case 2: replies->setFocus(); break;
		case 3: color->showPopup(); break;
		case 4: personal->toggle(); break;
		default:
			insert(row->text());
			break;
		}
	};
	QObject::connect(list, &QListWidget::itemActivated, box, activate);
	QObject::connect(search, &QLineEdit::returnPressed, box, [=] { activate(list->currentItem()); });
	for (auto button : buttons->findChildren<QPushButton*>()) button->setAutoDefault(false);
	QObject::connect(buttons, &QDialogButtonBox::rejected, box, &QDialog::reject);
	QObject::connect(buttons, &QDialogButtonBox::accepted, box, [=] {
		auto &prefs = Core::App().settings();
		prefs.writePref<QByteArray>(key + "/note", note->toPlainText().toUtf8());
		prefs.writePref<QByteArray>(templates, replies->toPlainText().toUtf8());
		prefs.writePref<int>(key + "/color", color->currentIndex());
		Local::writeSettings();
		auto pins = QSettings(cWorkingDir() + u"tdata/reactions.ini"_q, QSettings::IniFormat);
		if (!personal->isChecked()) pins.remove(local);
		else if (!pins.contains(local)) pins.setValue(local, pins.value(reactions).toStringList());
		parent->window()->update();
		box->accept();
	});
	box->open();
}

}
