#include "plugins/components/local_name.h"
#include "plugins/components/local_name_store.h"

#include <QtCore/QPointer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <cassert>

namespace {

using namespace Plugins::LocalName;

void Drain() {
	QCoreApplication::processEvents();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QDialog *Visible(QWidget &parent) {
	for (const auto dialog : parent.findChildren<QDialog*>()) {
		if (dialog->isVisible()) return dialog;
	}
	return nullptr;
}

QPushButton *Button(QDialog *dialog, QDialogButtonBox::ButtonRole role) {
	const auto box = dialog->findChild<QDialogButtonBox*>();
	for (const auto button : box->buttons()) {
		if (box->buttonRole(button) == role) return qobject_cast<QPushButton*>(button);
	}
	return nullptr;
}

void CheckNames() {
	assert(Clean(QStringLiteral("   А\n\tБ\r\nВ\u2028Г\u2029Д  ")) == QStringLiteral("А Б В Г Д"));
	assert(Clean(QStringLiteral("А\0\x01\u200E\u200F\u202E\u2066\u2069\uFEFFБ")) == QStringLiteral("АБ"));
	assert(Clean(QStringLiteral(" \u200D\uFE0F\u200B \u200D")).isEmpty());
	assert(Clean(QStringLiteral("\u115F\u1160\u3164\uFFA0\u2800")).isEmpty());
	assert(Clean(QStringLiteral("\u3164А\u2800 \uFFA0Б\u2800")) == QStringLiteral("А Б"));
	assert(Clean(QStringLiteral("A\u200DБ")) == QStringLiteral("AБ"));
	const auto emoji = QStringLiteral("🇺🇳👩🏽‍💻👨‍👨‍👧‍👦✈️");
	assert(Clean(emoji) == emoji);
	assert(Clean(QString(QChar(0xD800)) + emoji + QChar(0xDC00)) == emoji);
	const auto name = QString(63, QLatin1Char('a'));
	assert(Clean(name + QStringLiteral("🤗b")) == (name + QStringLiteral("🤗")));
	assert(Clean(name + QStringLiteral("e\u0301")) == name);
	assert(Clean(name + QStringLiteral("👩‍💻")) == name);
	assert(Clean(name + QStringLiteral("🇺🇳")) == name);
	assert(Clean(name + name).size() == 64);
}

void CheckStorage() {
	const auto first = Key(9007199254740992ULL, 0x8000000000000001ULL);
	const auto other = Key(9007199254740993ULL, 0x8000000000000001ULL);
	const auto group = Key(9007199254740992ULL, 0x8001000000000001ULL);
	const auto original = QJsonObject{ { QStringLiteral("enabled"), true } };
	auto settings = WithAlias(original, first, QStringLiteral("Один"));
	assert(settings && Names(*settings).size() == 1);
	settings = WithAlias(*settings, other, QStringLiteral("Два"));
	settings = WithAlias(*settings, group, QStringLiteral("Группа"));
	assert(Names(*settings).size() == 3);
	assert(Names(*settings).value(first).toString() == QStringLiteral("Один"));
	settings = WithAlias(*settings, first, {});
	assert(!Names(*settings).contains(first));
	assert(Names(*settings).value(other).toString() == QStringLiteral("Два"));
	settings = WithAlias(*settings, other, {});
	settings = WithAlias(*settings, group, {});
	assert(settings && *settings == original);
	settings->insert(QStringLiteral("desktop_names"), false);
	assert(!WithAlias(*settings, first, QStringLiteral("Тест")));
}

void CheckEditor(QWidget &parent) {
	auto writes = 0;
	auto saved = QString();
	const auto save = [&](QString alias) {
		saved = alias;
		return ++writes > 1;
	};
	const auto original = QStringLiteral("<a href='https://invalid.example'>Имя</a>");
	Show(&parent, original, {}, save);
	auto dialog = QPointer<QDialog>(Visible(parent));
	assert(dialog);
	auto found = false;
	for (const auto label : dialog->findChildren<QLabel*>()) {
		assert(label->textFormat() == Qt::PlainText);
		if (label->text() == original) found = true;
	}
	assert(found);
	const auto field = dialog->findChild<QLineEdit*>();
	const auto apply = Button(dialog, QDialogButtonBox::AcceptRole);
	assert(!apply->isEnabled());
	assert(!Button(dialog, QDialogButtonBox::ResetRole)->isEnabled());
	field->setText(QStringLiteral(" \u202E  "));
	assert(!apply->isEnabled());
	field->setText(QStringLiteral("  <b>Имя</b>\u202E  "));
	apply->click();
	assert(saved == QStringLiteral("<b>Имя</b>"));
	assert(dialog && dialog->isVisible());
	auto failed = false;
	for (const auto label : dialog->findChildren<QLabel*>()) {
		if (label->isVisible() && label->text().contains(QStringLiteral("Не удалось"))) failed = true;
	}
	assert(failed);
	apply->click();
	Drain();
	assert(!dialog && writes == 2);
	Show(&parent, original, saved, save);
	dialog = Visible(parent);
	assert(dialog->findChild<QLineEdit*>()->text() == saved);
	Button(dialog, QDialogButtonBox::ResetRole)->click();
	Drain();
	assert(!dialog && saved.isEmpty() && writes == 3);

	Show(&parent, original, original, save);
	dialog = Visible(parent);
	Show(&parent, original, original, save);
	assert(!dialog || !dialog->isVisible());
	if (dialog) Button(dialog, QDialogButtonBox::AcceptRole)->click();
	Drain();
	assert(!dialog && Visible(parent));
	Button(Visible(parent), QDialogButtonBox::RejectRole)->click();
	Drain();
	assert(!Visible(parent) && writes == 3);
	Show(&parent, original, original, [&](QString) {
		Show(&parent, original, original, save);
		return true;
	});
	dialog = Visible(parent);
	Button(dialog, QDialogButtonBox::AcceptRole)->click();
	Drain();
	assert(!dialog && Visible(parent));
	Close();
	Drain();
	assert(!Visible(parent));
	auto temporary = new QWidget();
	Show(temporary, original, original, [&](QString) {
		delete temporary;
		return false;
	});
	dialog = Visible(*temporary);
	Button(dialog, QDialogButtonBox::AcceptRole)->click();
	assert(!dialog);
	Close();
}

} // namespace

int main(int argc, char **argv) {
	QApplication app(argc, argv);
	QWidget parent;
	CheckNames();
	CheckStorage();
	CheckEditor(parent);
}
