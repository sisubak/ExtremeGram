#include "plugins/components/wpm_test.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <cassert>

namespace {

void Drain() {
	QCoreApplication::processEvents();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QDialog *Dialog() {
	Drain();
	for (auto widget : QApplication::topLevelWidgets()) {
		if (auto dialog = qobject_cast<QDialog*>(widget); dialog && dialog->isVisible()) {
			return dialog;
		}
	}
	return nullptr;
}

void Click(QDialog *dialog, const QString &text) {
	for (const auto button : dialog->findChildren<QPushButton*>()) {
		if (button->isVisible() && button->text() == text) {
			button->click();
			Drain();
			return;
		}
	}
	assert(false);
}

bool Shows(QDialog *dialog, const QString &text) {
	for (const auto label : dialog->findChildren<QLabel*>()) {
		if (label->isVisible() && label->text().contains(text)) return true;
	}
	return false;
}

QLineEdit *Field(QDialog *dialog) {
	for (const auto field : dialog->findChildren<QLineEdit*>()) {
		if (field->isVisible() && !qobject_cast<QSpinBox*>(field->parent())) return field;
	}
	return nullptr;
}

void Type(QLineEdit *input, const QString &text) {
	for (const auto ch : text) {
		auto event = QKeyEvent(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
		QApplication::sendEvent(input, &event);
	}
}

} // namespace

int main(int argc, char *argv[]) {
	using namespace Plugins::WpmTest;
	auto app = QApplication(argc, argv);
	auto saved = QJsonObject{ { QStringLiteral("unrelated"), 42 } };
	auto allowSave = false;
	Show(nullptr, saved, [&](QJsonObject next) {
		if (!allowSave) return false;
		saved = next;
		return true;
	});
	auto dialog = QPointer<QDialog>(Dialog());
	assert(dialog);
	Show(nullptr, {}, {});
	assert(Dialog() == dialog);
	auto duration = dialog->findChild<QSpinBox*>();
	assert(duration->value() == 60);
	duration->setValue(5);
	dialog->findChild<QCheckBox*>()->setChecked(true);
	auto custom = Field(dialog);
	custom->setText(QStringLiteral("123 !!!"));
	Click(dialog, QStringLiteral("Открыть тест"));
	assert(Shows(dialog, QStringLiteral("Введите русские слова")));
	custom->setText(QStringLiteral("Ёж!"));
	Click(dialog, QStringLiteral("Открыть тест"));
	assert(Shows(dialog, QStringLiteral("Не удалось сохранить")));
	allowSave = true;
	Click(dialog, QStringLiteral("Открыть тест"));
	assert(saved.value(QStringLiteral("unrelated")).toInt() == 42);
	assert(saved.value(QStringLiteral("custom_time")).toString() == QStringLiteral("5"));
	assert(Shows(dialog, QStringLiteral("еж")));
	auto input = Field(dialog);
	assert(input && input->hasFocus());
	Type(input, QStringLiteral("1a   "));
	assert(input->text().isEmpty());
	Type(input, QStringLiteral("ЁЖ "));
	assert(Shows(dialog, QStringLiteral("100%")));
	Type(input, QStringLiteral("лес е"));
	assert(Shows(dialog, QStringLiteral("50%")));
	auto loop = QEventLoop();
	QTimer::singleShot(5500, &loop, &QEventLoop::quit);
	loop.exec();
	assert(!input->isEnabled());
	assert(Shows(dialog, QStringLiteral("24 слов/мин")));
	assert(Shows(dialog, QStringLiteral("50%")));
	Click(dialog, QStringLiteral("Начать заново"));
	assert(input->isEnabled() && input->text().isEmpty());
	assert(dialog->findChild<QProgressBar*>()->value() == 5);
	Click(dialog, QStringLiteral("Настройки"));
	auto mode = dialog->findChild<QComboBox*>();
	mode->setCurrentIndex(2);
	Click(dialog, QStringLiteral("Открыть тест"));
	for (auto i = 0; i != 250; ++i) Type(input, QStringLiteral("еж "));
	assert(!input->isEnabled());
	assert(Shows(dialog, QStringLiteral("100%")));
	assert(!Shows(dialog, QStringLiteral("слов/мин")));
	Close();
	Drain();
	assert(!dialog);
	Show(nullptr, saved, {});
	dialog = Dialog();
	assert(dialog->findChild<QSpinBox*>()->value() == 5);
	assert(Field(dialog)->text() == QStringLiteral("Ёж!"));
	mode = dialog->findChild<QComboBox*>();
	assert(mode->currentIndex() == 2);
	mode->setCurrentIndex(1);
	dialog->findChild<QCheckBox*>()->setChecked(false);
	Click(dialog, QStringLiteral("Открыть тест"));
	Type(Field(dialog), QStringLiteral("проба "));
	assert(!Shows(dialog, QStringLiteral("Точность")));
	assert(Shows(dialog, QStringLiteral("слов/мин")));
	Close();
	Close();
	Drain();
	assert(!dialog);
}
