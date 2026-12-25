#include "plugins/components/wpm_test.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtGui/QRegularExpressionValidator>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStackedLayout>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <array>
#include <utility>

namespace Plugins::WpmTest {
namespace {

constexpr auto kDurations = std::array{ 15, 30, 60, 120 };
constexpr auto kRoundSize = 250;
constexpr auto kMaxLength = 32;

QString Normalize(QString word) {
	return word.toLower().replace(QChar(0x0451), QChar(0x0435)); // ё → е
}

QStringList Pool(const QString &custom) {
	const auto words = custom.isEmpty()
		? QStringLiteral(
			"апрель лестница бумага строчка заря холм озеро поезд скала орех "
			"ветка письмо камень берег краска точка вспышка горка тепло гараж "
			"рисунок туман сапоги мастер снегирь пирог синица зонт рояль вдох "
			"окно мысль огонь лодка тропа солнце дождь компас парус песня "
			"тишина мост карта улица чай облако луна сказка снег поле "
			"шарф утро школа звезда рынок линия океан платформа путь цветок")
		: Normalize(custom.simplified()).remove(
			QRegularExpression(QStringLiteral("[^а-я ]")));
	return words.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

class Window final : public QDialog {
public:
	Window(QWidget *parent, QJsonObject settings, std::function<bool(QJsonObject)> save)
	: QDialog(parent)
	, _settings(std::move(settings))
	, _save(std::move(save)) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(QStringLiteral("Тест скорости набора"));
		auto setup = new QWidget(this);
		auto form = new QFormLayout(setup);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		const auto index = _settings.value(QStringLiteral("time_selector")).toInt(2);
		auto ok = false;
		const auto seconds = _settings.value(QStringLiteral("custom_time")).toString().toInt(&ok);
		_duration->setRange(5, 3600);
		_duration->setSuffix(QStringLiteral(" с"));
		_duration->setValue((index >= 0 && index < int(kDurations.size()))
			? kDurations[index] : (ok ? seconds : 60));
		form->addRow(QStringLiteral("Время"), _duration);
		_mode->addItems({ QStringLiteral("Скорость и точность"),
			QStringLiteral("Только скорость"), QStringLiteral("Только точность") });
		_mode->setCurrentIndex(_settings.value(QStringLiteral("no_accuracy")).toBool()
			? 1 : (_settings.value(QStringLiteral("no_wpm")).toBool() ? 2 : 0));
		form->addRow(QStringLiteral("Результат"), _mode);
		_useCustom->setChecked(_settings.value(QStringLiteral("use_custom_words")).toBool());
		form->addRow(_useCustom);
		_custom->setMaxLength(5000);
		_custom->setText(_settings.value(QStringLiteral("custom_words")).toString().simplified());
		_custom->setPlaceholderText(QStringLiteral("Русские слова через пробел"));
		_custom->setEnabled(_useCustom->isChecked());
		connect(_useCustom, &QCheckBox::toggled, _custom, &QWidget::setEnabled);
		form->addRow(_custom);
		_note->setWordWrap(true);
		instructions();
		form->addRow(_note);
		auto start = new QPushButton(QStringLiteral("Открыть тест"), setup);
		start->setDefault(true);
		connect(start, &QPushButton::clicked, this, &Window::apply);
		form->addRow(start);
		_pages->addWidget(setup);

		auto round = new QWidget(this);
		auto layout = new QVBoxLayout(round);
		layout->setSpacing(12);
		layout->addWidget(_remaining);
		auto font = _word->font();
		font.setBold(true);
		font.setPixelSize(24);
		_word->setFont(font);
		for (const auto label : { _word, _upcoming, _status, _score }) {
			label->setAlignment(Qt::AlignCenter);
			label->setWordWrap(true);
			label->setTextFormat(Qt::PlainText);
			label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		}
		layout->addWidget(_word);
		layout->addWidget(_upcoming);
		_input->setPlaceholderText(QStringLiteral("Напечатайте выделенное слово"));
		_input->setMaxLength(kMaxLength + 1);
		_input->setValidator(new QRegularExpressionValidator(
			QRegularExpression(QStringLiteral("[А-Яа-яЁё]{0,%1} ?").arg(kMaxLength)), _input));
		connect(_input, &QLineEdit::textEdited, this, &Window::edit);
		layout->addWidget(_input);
		layout->addWidget(_status);
		layout->addWidget(_score);
		auto buttons = new QHBoxLayout();
		auto back = new QPushButton(QStringLiteral("Настройки"), round);
		auto again = new QPushButton(QStringLiteral("Начать заново"), round);
		back->setAutoDefault(false);
		again->setAutoDefault(false);
		connect(back, &QPushButton::clicked, this, [this] {
			_timer.stop();
			instructions();
			_pages->setCurrentIndex(0);
		});
		connect(again, &QPushButton::clicked, this, &Window::reset);
		buttons->addWidget(back);
		buttons->addWidget(again);
		layout->addLayout(buttons);
		_pages->addWidget(round);
		_remaining->setFormat(QStringLiteral("%v с"));
		connect(&_timer, &QTimer::timeout, this, &Window::refresh);
		connect(this, &QDialog::finished, &_timer, &QTimer::stop);
		resize(440, 320);
	}

private:
	void instructions() {
		_note->setText(QStringLiteral("Таймер запустится с первой буквы. "
			"Завершайте каждое слово пробелом. Буквы е и ё равнозначны."));
	}

	void apply() {
		const auto custom = _useCustom->isChecked() ? _custom->text() : QString();
		_pool = Pool(custom);
		if ((_useCustom->isChecked() && custom.isEmpty()) || _pool.isEmpty()
				|| std::any_of(_pool.cbegin(), _pool.cend(), [](const QString &word) {
					return word.size() > kMaxLength;
				})) {
			_note->setText(QStringLiteral("Введите русские слова длиной до %1 букв.").arg(kMaxLength));
			_custom->setFocus();
			return;
		}
		auto next = _settings;
		const auto seconds = _duration->value();
		const auto preset = std::find(kDurations.begin(), kDurations.end(), seconds);
		next.insert(QStringLiteral("time_selector"), int(preset - kDurations.begin()));
		next.insert(QStringLiteral("custom_time"), QString::number(seconds));
		next.insert(QStringLiteral("no_accuracy"), _mode->currentIndex() == 1);
		next.insert(QStringLiteral("no_wpm"), _mode->currentIndex() == 2);
		next.insert(QStringLiteral("use_custom_words"), _useCustom->isChecked());
		next.insert(QStringLiteral("custom_words"), _custom->text());
		if (next != _settings && _save && !_save(next)) {
			_note->setText(QStringLiteral("Не удалось сохранить настройки. Попробуйте снова."));
			return;
		}
		_settings = next;
		_pages->setCurrentIndex(1);
		reset();
	}

	void reset() {
		_timer.stop();
		_clock.invalidate();
		_words.clear();
		for (auto i = 0; i < kRoundSize; ++i) {
			_words.push_back(_pool.at(QRandomGenerator::global()->bounded(int(_pool.size()))));
		}
		_total = _correct = 0;
		_remaining->setRange(0, _duration->value());
		_status->setText(QStringLiteral("Подтверждайте слова пробелом"));
		_input->clear();
		_input->setEnabled(true);
		_input->setFocus();
		prompt();
		refresh();
	}

	void prompt() {
		_word->setText(_words.at(_total));
		_upcoming->setText(_words.mid(_total + 1, 3).join(QStringLiteral("   ")));
	}

	void edit(const QString &text) {
		if (_clock.isValid() && _clock.elapsed() >= _duration->value() * 1000) {
			refresh();
			return;
		}
		const auto value = Normalize(text.trimmed());
		if (value.isEmpty()) {
			_input->clear();
			return;
		}
		if (!_clock.isValid()) {
			_clock.start();
			_timer.start(100);
		}
		if (!text.endsWith(QLatin1Char(' '))) return;
		const auto expected = _words.at(_total++);
		_input->clear();
		_correct += (value == expected);
		if (_mode->currentIndex() != 1) {
			_status->setText((value == expected) ? QStringLiteral("Верно")
				: QStringLiteral("Опечатка в слове «%1»").arg(expected));
		}
		if (_total < kRoundSize) prompt();
		refresh();
	}

	void refresh() {
		const auto limit = qint64(_duration->value()) * 1000;
		const auto elapsed = _clock.isValid() ? std::min<qint64>(_clock.elapsed(), limit) : 0;
		const auto left = int((limit - elapsed + 999) / 1000);
		_remaining->setValue(left);
		auto scores = QStringList();
		if (_mode->currentIndex() != 2) {
			scores << QStringLiteral("%1 слов/мин").arg(_total * 60000 / std::max<qint64>(100, elapsed));
		}
		if (_mode->currentIndex() != 1) {
			scores << (_total ? QStringLiteral("Точность %1%").arg(100 * _correct / _total)
				: QStringLiteral("Точность —"));
		}
		_score->setText(scores.join(QStringLiteral("   ·   ")));
		if (!left || _total == kRoundSize) {
			_timer.stop();
			_input->setEnabled(false);
			_word->setText(QStringLiteral("Тест завершён"));
			_upcoming->setText(QStringLiteral("Введено слов — %1").arg(_total));
		}
	}

	QJsonObject _settings;
	std::function<bool(QJsonObject)> _save;
	QStackedLayout *const _pages = new QStackedLayout(this);
	QSpinBox *const _duration = new QSpinBox(this);
	QComboBox *const _mode = new QComboBox(this);
	QCheckBox *const _useCustom = new QCheckBox(QStringLiteral("Свои слова"), this);
	QLineEdit *const _custom = new QLineEdit(this);
	QLabel *const _note = new QLabel(this);
	QProgressBar *const _remaining = new QProgressBar(this);
	QLabel *const _word = new QLabel(this);
	QLabel *const _upcoming = new QLabel(this);
	QLabel *const _status = new QLabel(this);
	QLabel *const _score = new QLabel(this);
	QLineEdit *const _input = new QLineEdit(this);
	QStringList _pool;
	QStringList _words;
	QTimer _timer;
	QElapsedTimer _clock;
	int _total = 0;
	int _correct = 0;
};

QPointer<Window> window;

} // namespace

void Show(QWidget *parent, QJsonObject settings, std::function<bool(QJsonObject)> save) {
	if (!window) {
		window = new Window(parent, std::move(settings), std::move(save));
		QObject::connect(window, &QDialog::finished, window, [] { window.clear(); });
	}
	window->show();
	window->raise();
	window->activateWindow();
}

void Close() {
	if (window) window->close();
}

} // namespace Plugins::WpmTest
