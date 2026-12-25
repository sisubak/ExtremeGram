#include "plugins/components/local_name.h"

#include <QtCore/QPointer>
#include <QtCore/QTextBoundaryFinder>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <utility>

namespace Plugins::LocalName {
namespace {

constexpr auto kLimit = 64;

QPointer<QDialog> editorWindow;

QString SingleLine(const QString &value, int limit) {
	auto result = QString();
	auto count = 0;
	auto cut = 0;
	auto flag = false;
	auto emoji = false;
	for (auto i = 0; i < value.size(); ++i) {
		const auto ch = value.at(i);
		auto code = uint(ch.unicode());
		if (ch.isHighSurrogate() && i + 1 < value.size()
				&& value.at(i + 1).isLowSurrogate()) {
			code = QChar::surrogateToUcs4(ch, value.at(i + 1));
		} else if (ch.isSurrogate()) {
			continue;
		}
		// Qt classifies Hangul fillers and the blank Braille cell as letters
		// or symbols. Treat them as spaces before trimming and counting.
		if (code == 0x115F || code == 0x1160 || code == 0x3164
				|| code == 0xFFA0 || code == 0x2800) {
			code = 0x20;
		}
		const auto category = QChar::category(code);
		// Keep emoji joiners and the tag sequences used by subdivision flags.
		const auto tag = flag && code >= 0xE0020 && code <= 0xE007F;
		const auto joiner = emoji && code == 0x200D && i + 1 < value.size();
		flag = (code == 0x1F3F4) || (tag && code != 0xE007F);
		emoji = (category == QChar::Symbol_Other)
			|| (emoji && (code == 0xFE0F || (code >= 0x1F3FB && code <= 0x1F3FF)));
		if (QChar::isSpace(code)) {
			if (result.isEmpty() || result.endsWith(QLatin1Char(' '))) {
				continue;
			}
			result += QLatin1Char(' ');
		} else if (category == QChar::Other_Control
				|| (category == QChar::Other_Format && !tag && !joiner)
				|| (result.isEmpty() && QChar::isMark(code))) {
			if (ch.isHighSurrogate()) {
				++i;
			}
			continue;
		} else {
			result += ch;
			if (ch.isHighSurrogate()) {
				result += value.at(++i);
			}
		}
		if (++count == limit) {
			cut = result.size();
		} else if (count > limit) {
			// A 65th code point can extend the last visible character.
			auto finder = QTextBoundaryFinder(QTextBoundaryFinder::Grapheme, result);
			finder.setPosition(cut);
			result.truncate(finder.isAtBoundary() ? cut : finder.toPreviousBoundary());
			break;
		}
	}
	result = result.trimmed();
	if (result.endsWith(QChar(0x200D))) result.chop(1);
	return result;
}

class Editor final : public QDialog {
public:
	Editor(QWidget *parent, QString originalName, QString alias, Save save)
	: QDialog(parent)
	, _save(std::move(save)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(QStringLiteral("Локальное имя"));
		setMinimumWidth(360);
		const auto layout = new QVBoxLayout(this);
		const auto label = [&](const QString &text) {
			const auto result = new QLabel(this);
			result->setTextFormat(Qt::PlainText);
			result->setWordWrap(true);
			result->setText(text);
			layout->addWidget(result);
			return result;
		};
		label(QStringLiteral("Имя в Telegram"));
		const auto original = label(SingleLine(originalName, 256));
		auto font = original->font();
		font.setBold(true);
		original->setFont(font);
		layout->addSpacing(6);
		label(QStringLiteral("Локальное имя (до 64 символов)"));
		const auto field = new QLineEdit(this);
		field->setText(Clean(alias));
		layout->addWidget(field);
		label(QStringLiteral("Это имя видно только в списке чатов и в заголовке "
			"чата на этом компьютере."));
		_error = label(QStringLiteral("Не удалось сохранить изменения. Повторите попытку."));
		_error->hide();
		const auto buttons = new QDialogButtonBox(this);
		const auto reset = buttons->addButton(QStringLiteral("Сбросить"), QDialogButtonBox::ResetRole);
		const auto cancel = buttons->addButton(QStringLiteral("Отмена"), QDialogButtonBox::RejectRole);
		const auto apply = buttons->addButton(QStringLiteral("Сохранить"), QDialogButtonBox::AcceptRole);
		layout->addWidget(buttons);
		apply->setDefault(true);
		apply->setEnabled(!field->text().isEmpty());
		reset->setEnabled(!alias.isEmpty());
		connect(field, &QLineEdit::textChanged, this, [=](const QString &text) {
			apply->setEnabled(!Clean(text).isEmpty());
		});
		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(reset, &QPushButton::clicked, this, [this] { submit({}); });
		connect(apply, &QPushButton::clicked, this, [this, field] {
			const auto name = Clean(field->text());
			if (!name.isEmpty()) {
				submit(name);
			}
		});
		connect(this, &QDialog::finished, this, [this] {
			if (editorWindow == this) {
				editorWindow.clear();
			}
		});
		field->selectAll();
		field->setFocus();
	}

private:
	void submit(QString name) {
		if (editorWindow != this || !_save) return;
		// A save can synchronously close the editor or tear down its parent.
		const auto guard = QPointer<Editor>(this);
		auto save = std::exchange(_save, {});
		const auto success = save(std::move(name));
		if (!guard || editorWindow != this) return;
		if (success) {
			accept();
		} else {
			_save = std::move(save);
			_error->show();
		}
	}

	Save _save;
	QLabel *_error = nullptr;
};

} // namespace

QString Clean(QString value) {
	return SingleLine(value, kLimit);
}

void Show(QWidget *parent, QString originalName, QString alias, Save save) {
	Close();
	if (!save) return;
	editorWindow = new Editor(parent, std::move(originalName), std::move(alias), std::move(save));
	editorWindow->show();
}

void Close() {
	if (editorWindow) editorWindow->close();
}

} // namespace Plugins::LocalName
