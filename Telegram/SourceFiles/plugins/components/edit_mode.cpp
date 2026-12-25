#include "plugins/components/edit_mode.h"

#include "plugins/components/edit_mode_layout.h"

#include <QtCore/QPointer>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>
#include <array>
#include <utility>

namespace Plugins::EditMode {
namespace {

using Save = std::function<bool(QJsonObject)>;
constexpr auto kCount = int(kDefaultOrder.size());
QPointer<QDialog> editor;

QString Title(Action action) {
	switch (action) {
	case Action::Search: return QStringLiteral("Поиск");
	case Action::Call: return QStringLiteral("Звонки");
	case Action::Recent: return QStringLiteral("Недавние действия");
	case Action::Admins: return QStringLiteral("Администраторы");
	case Action::Info: return QStringLiteral("Боковая панель");
	}
	return {};
}

class Editor final : public QDialog {
public:
	Editor(QWidget *parent, QJsonObject settings, Save save)
	: QDialog(parent)
	, _settings(std::move(settings))
	, _layout(Read(_settings))
	, _save(std::move(save)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(QStringLiteral("Верхняя панель чата"));
		setMinimumWidth(360);
		const auto layout = new QVBoxLayout(this);
		layout->setContentsMargins(18, 16, 18, 16);
		layout->setSpacing(12);
		const auto note = [&](const QString &text) {
			const auto label = new QLabel(text, this);
			label->setWordWrap(true);
			layout->addWidget(label);
			return label;
		};
		note(QStringLiteral("Отметьте нужные кнопки. В обычном чате они будут "
			"расположены слева направо в порядке списка."));
		const auto grid = new QGridLayout();
		grid->setColumnStretch(0, 1);
		grid->setSpacing(6);
		layout->addLayout(grid);
		for (auto i = 0; i != kCount; ++i) {
			auto &row = _rows[i];
			row.check = new QCheckBox(this);
			grid->addWidget(row.check, i, 0);
			connect(row.check, &QCheckBox::clicked, this, [this, i](bool shown) {
				_layout.hidden[int(_layout.order[i])] = !shown;
			});
			const auto arrow = [&](int step) {
				const auto button = new QToolButton(this);
				button->setArrowType(step < 0 ? Qt::UpArrow : Qt::DownArrow);
				button->setEnabled(i + step >= 0 && i + step < kCount);
				grid->addWidget(button, i, step < 0 ? 1 : 2);
				connect(button, &QToolButton::clicked, this, [this, i, step] {
					const auto to = i + step;
					std::swap(_layout.order[i], _layout.order[to]);
					refresh();
					const auto next = (step < 0) ? _rows[to].up : _rows[to].down;
					if (next->isEnabled()) next->setFocus();
					else _rows[to].check->setFocus();
				});
				return button;
			};
			row.up = arrow(-1);
			row.down = arrow(1);
		}
		refresh();
		note(QStringLiteral("Доступность кнопок зависит от чата. Кнопки «Назад» "
			"и «Меню» остаются на своих местах."));
		_error = note(QStringLiteral("Не удалось сохранить изменения. Попробуйте ещё раз."));
		_error->hide();
		const auto buttons = new QDialogButtonBox(this);
		layout->addWidget(buttons);
		const auto reset = buttons->addButton(
			QStringLiteral("Сбросить"), QDialogButtonBox::ResetRole);
		const auto cancel = buttons->addButton(
			QStringLiteral("Отмена"), QDialogButtonBox::RejectRole);
		const auto apply = buttons->addButton(
			QStringLiteral("Сохранить"), QDialogButtonBox::AcceptRole);
		apply->setDefault(true);
		connect(reset, &QPushButton::clicked, this, [this] {
			_layout = Layout();
			refresh();
		});
		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		connect(apply, &QPushButton::clicked, this, &Editor::submit);
		connect(this, &QDialog::finished, this, [this] {
			if (editor == this) editor.clear();
		});
	}

private:
	struct Row {
		QCheckBox *check;
		QToolButton *up;
		QToolButton *down;
	};

	void refresh() {
		for (auto i = 0; i != kCount; ++i) {
			const auto &row = _rows[i];
			const auto action = _layout.order[i];
			const auto title = Title(action);
			row.check->setText(title);
			row.check->setChecked(!_layout.hidden[int(action)]);
			row.up->setToolTip(QStringLiteral("Переместить «%1» вверх").arg(title));
			row.down->setToolTip(QStringLiteral("Переместить «%1» вниз").arg(title));
			row.up->setAccessibleName(row.up->toolTip());
			row.down->setAccessibleName(row.down->toolTip());
		}
	}

	void submit() {
		if (editor != this || !_save) return;
		const auto guard = QPointer<Editor>(this);
		auto save = std::exchange(_save, {});
		const auto success = save(Write(_settings, _layout));
		if (!guard || editor != this) return;
		if (success) {
			accept();
		} else {
			_save = std::move(save);
			_error->show();
		}
	}

	const QJsonObject _settings;
	Layout _layout;
	Save _save;
	std::array<Row, kCount> _rows = {};
	QLabel *_error = nullptr;
};

} // namespace

void Show(QWidget *parent, QJsonObject settings, std::function<bool(QJsonObject)> save) {
	Close();
	if (!save) return;
	editor = new Editor(parent, std::move(settings), std::move(save));
	editor->show();
}

void Close() {
	if (editor) editor->close();
}

} // namespace Plugins::EditMode
