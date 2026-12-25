#include "plugins/components/edit_mode.h"
#include "plugins/components/edit_mode_layout.h"

#include <QtCore/QPointer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <cassert>

namespace {

using namespace Plugins::EditMode;

const auto kKey = QStringLiteral("desktop_chat_buttons");
const auto kOther = QJsonObject{ { QStringLiteral("other"), 17 } };

void CheckLayout() {
	auto layout = Layout();
	std::swap(layout.order[0], layout.order[3]);
	layout.hidden[int(Action::Admins)] = true;
	auto settings = Write(kOther, layout);
	assert(Read(settings) == layout);
	assert(!Read(settings).allows(Action::Admins));
	assert(Write(settings, Layout()) == kOther);
	const auto items = settings.value(kKey).toArray();
	for (const auto id : { -1, 5, 1 }) {
		auto copy = items;
		auto first = copy.at(0).toObject();
		first.insert(QStringLiteral("action"), id);
		copy.replace(0, first);
		settings.insert(kKey, copy);
		assert(Read(settings) == Layout());
	}
	auto copy = items;
	copy.replace(3, QJsonObject{ { QStringLiteral("action"), 0 } });
	settings.insert(kKey, copy);
	assert(Read(settings) == Layout());
	copy.removeLast();
	settings.insert(kKey, copy);
	assert(Read(settings) == Layout());
}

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

QCheckBox *Check(QDialog *dialog, int row) {
	const auto grid = dialog->findChild<QGridLayout*>();
	return qobject_cast<QCheckBox*>(grid->itemAtPosition(row, 0)->widget());
}

QToolButton *Arrow(QDialog *dialog, int row, Qt::ArrowType arrow) {
	const auto grid = dialog->findChild<QGridLayout*>();
	const auto item = grid->itemAtPosition(row, (arrow == Qt::UpArrow) ? 1 : 2);
	const auto button = qobject_cast<QToolButton*>(item->widget());
	assert(button->arrowType() == arrow);
	assert(button->accessibleName().contains(Check(dialog, row)->text()));
	return button;
}

void CheckEditor(QWidget &parent) {
	using Buttons = QDialogButtonBox;
	auto writes = 0;
	auto saved = kOther;
	const auto save = [&](QJsonObject value) {
		if (++writes == 1) return false;
		saved = value;
		return true;
	};
	Show(&parent, saved, save);
	auto dialog = QPointer<QDialog>(Visible(parent));
	assert(dialog && dialog->findChildren<QCheckBox*>().size() == 5);
	assert(!Arrow(dialog, 0, Qt::UpArrow)->isEnabled());
	assert(!Arrow(dialog, 4, Qt::DownArrow)->isEnabled());
	assert(Check(dialog, 3)->text() == QStringLiteral("Администраторы"));
	Check(dialog, 3)->click();
	Arrow(dialog, 3, Qt::DownArrow)->click();
	assert(Check(dialog, 3)->isChecked() && !Check(dialog, 4)->isChecked());
	assert(Check(dialog, 4)->text() == QStringLiteral("Администраторы"));
	Arrow(dialog, 1, Qt::UpArrow)->click();
	assert(Check(dialog, 0)->text() == QStringLiteral("Звонки"));
	assert(writes == 0);
	Button(dialog, Buttons::AcceptRole)->click();
	assert(dialog && dialog->isVisible());
	auto failed = false;
	for (const auto label : dialog->findChildren<QLabel*>()) {
		if (label->isVisible() && label->text().contains(QStringLiteral("Не удалось"))) failed = true;
	}
	assert(failed);
	Button(dialog, Buttons::AcceptRole)->click();
	Drain();
	assert(!dialog && writes == 2);
	const auto layout = Read(saved);
	assert(layout.order[0] == Action::Call && layout.order[4] == Action::Admins);
	assert(!layout.allows(Action::Admins) && layout.allows(Action::Info));
	Show(&parent, saved, save);
	dialog = Visible(parent);
	assert(!Check(dialog, 4)->isChecked());
	Button(dialog, Buttons::ResetRole)->click();
	assert(Check(dialog, 0)->text() == QStringLiteral("Поиск"));
	assert(Check(dialog, 3)->isChecked());
	Button(dialog, Buttons::RejectRole)->click();
	Drain();
	assert(!dialog && writes == 2 && Read(saved) == layout);
	Show(&parent, saved, save);
	dialog = Visible(parent);
	Show(&parent, saved, save);
	if (dialog) Button(dialog, Buttons::AcceptRole)->click();
	Drain();
	assert(!dialog && writes == 2);
	dialog = Visible(parent);
	Button(dialog, Buttons::ResetRole)->click();
	Button(dialog, Buttons::AcceptRole)->click();
	Drain();
	assert(!dialog && writes == 3 && saved == kOther);
	Show(&parent, saved, [&](QJsonObject) {
		Close();
		return false;
	});
	Button(Visible(parent), Buttons::AcceptRole)->click();
	Drain();
	assert(!Visible(parent));
}

} // namespace

int main(int argc, char **argv) {
	QApplication app(argc, argv);
	QWidget parent;
	CheckLayout();
	CheckEditor(parent);
}
