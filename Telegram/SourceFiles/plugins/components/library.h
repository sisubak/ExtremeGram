#pragma once

#include <QtCore/QSaveFile>
#include <QtCore/QSignalBlocker>
#include <QtCore/QMimeData>
#include <QtGui/QDropEvent>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QVBoxLayout>

namespace Plugins {

class PluginLibrary final : public QDialog {
public:
	explicit PluginLibrary(QWidget *parent) : QDialog(parent) {
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(u"ExtremeGram · Плагины"_q);
		setAcceptDrops(PythonAvailable());
		resize(565, 615);
		setMinimumWidth(440);
		setStyleSheet(u"QDialog, QScrollArea, QWidget#list {background:#151b24;color:#edf2fa}"
			"QLabel,QCheckBox {color:#dae4f1;background:transparent}"
			"QCheckBox::indicator {width:15px;height:15px;border:1px solid #8799b0;border-radius:8px}"
			"QCheckBox::indicator:checked {background:#62ddbc;border:1px solid #70ebc9}"
			"QCheckBox::indicator:unchecked {background:#172131}"
			"QComboBox QAbstractItemView {background:#263346;color:#edf2fa}"
			"QFrame#card {background:#222c3a;border:1px solid #334052;border-radius:16px}"
			"QLabel#muted {color:#a7b9d1} QLabel#error {color:#ffaf98}"
			"QLabel#active {color:#62ddbc} QLabel#title {font-size:19px;font-weight:600}"
			"QPushButton,QLineEdit,QComboBox,QSpinBox {color:#eaf1fa;background:#303e51;"
			"border:1px solid #40516a;border-radius:10px;padding:8px 11px}"
			"QPushButton:hover {background:#405675} QPushButton:pressed {background:#294468}"
			"QPushButton#primary {background:#3479c3;border-color:#5092d9;color:white}"
			"QPushButton#primary:hover {background:#408bd6} QPushButton:disabled {color:#91a2bc}"
			"QLineEdit:focus,QPushButton:focus {border:1px solid #72baff}"_q);
		const auto layout = new QVBoxLayout(this);
		layout->setContentsMargins(20, 20, 20, 16);
		layout->setSpacing(12);
		const auto top = new QHBoxLayout();
		layout->addLayout(top);
		top->addWidget(by_utf8xbot_82408(u"Мои плагины"_q, u"title"_q), 1);
		if (PythonAvailable()) {
			const auto addFile = new QPushButton(u"+  Добавить .plugin"_q);
			addFile->setObjectName(u"primary"_q);
			top->addWidget(addFile);
			connect(addFile, &QPushButton::clicked, this, [this] {
				const auto path = QFileDialog::getOpenFileName(this,
					u"Выбрать плагин"_q, QString(), u"exteraGram (*.plugin)"_q);
				if (!path.isEmpty()) by_utf8xbot_82410(path);
			});
		}
		layout->addWidget(by_utf8xbot_82408(PythonAvailable()
			? u"Перетащите файл сюда. Перед добавлением проверим совместимость."_q
			: u"В этой сборке доступна только загрузка библиотек."_q, u"muted"_q));
		const auto find = new QHBoxLayout();
		layout->addLayout(find);
		_query = new QLineEdit();
		_query->setPlaceholderText(u"Название, автор или ID"_q);
		_query->setClearButtonEnabled(true);
		find->addWidget(_query, 1);
		_status = new QComboBox();
		_status->addItems({ u"Все"_q, u"Активные"_q, u"Выключенные"_q, u"С ошибкой"_q });
		find->addWidget(_status);
		_area = new QScrollArea();
		_area->setFrameShape(QFrame::NoFrame);
		_area->setWidgetResizable(true);
		layout->addWidget(_area, 1);
		connect(_query, &QLineEdit::textChanged, this, [this] { by_utf8xbot_82409(); });
		connect(_status, &QComboBox::currentIndexChanged, this, [this] { by_utf8xbot_82409(); });
		const auto footer = new QHBoxLayout();
		layout->addLayout(footer);
		const auto action = [&](QString title, auto run) {
			const auto button = new QPushButton(title);
			button->setAutoDefault(false);
			footer->addWidget(button);
			connect(button, &QPushButton::clicked, this, run);
		};
		action(u"exteraStore"_q, [] { File::OpenUrl(u"https://exterastore.app/"_q); });
		action(u"Папка"_q, [] { File::Launch(Directory()); });
		action(u"Обновить"_q, [this] { Reload(); by_utf8xbot_82409(); });
		footer->addStretch();
		action(u"Готово"_q, [this] { accept(); });
		by_utf8xbot_82409();
	}

protected:
	void dragEnterEvent(QDragEnterEvent *event) override {
		const auto urls = event->mimeData()->urls();
		if (urls.size() == 1 && urls.front().isLocalFile()
			&& urls.front().toLocalFile().endsWith(u".plugin"_q)) event->acceptProposedAction();
	}

	void dropEvent(QDropEvent *event) override {
		const auto urls = event->mimeData()->urls();
		if (urls.size() != 1 || !urls.front().isLocalFile()) return;
		event->setDropAction(Qt::CopyAction);
		event->accept();
		by_utf8xbot_82410(urls.front().toLocalFile());
	}

private:
	static QLabel *by_utf8xbot_82408(QString text, QString role = {}) {
		const auto label = new QLabel();
		label->setObjectName(role);
		label->setTextFormat(Qt::PlainText);
		label->setWordWrap(true);
		label->setText(text);
		label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		return label;
	}

	void by_utf8xbot_82409() {
		const auto list = new QWidget();
		list->setObjectName(u"list"_q);
		const auto layout = new QVBoxLayout(list);
		layout->setContentsMargins(0, 0, 5, 0);
		layout->setSpacing(10);
		const auto filter = _status->currentIndex();
		for (const auto &info : List()) {
			const auto name = info.name.isEmpty() ? info.id : info.name;
			if ((filter == 1 && !info.loaded) || (filter == 2 && info.enabled)
				|| (filter == 3 && info.error.isEmpty())
				|| !(name + u" "_q + info.author + u" "_q + info.id)
					.contains(_query->text().trimmed(), Qt::CaseInsensitive)) continue;
			const auto card = new QFrame();
			card->setObjectName(u"card"_q);
			layout->addWidget(card);
			const auto body = new QVBoxLayout(card);
			body->setContentsMargins(16, 14, 16, 14);
			const auto top = new QHBoxLayout();
			body->addLayout(top);
			const auto heading = by_utf8xbot_82408(name);
			auto font = heading->font();
			font.setBold(true);
			heading->setFont(font);
			top->addWidget(heading, 1);
			const auto toggle = new QCheckBox(info.loaded ? u"Активен"_q : u"Включить"_q);
			toggle->setChecked(info.enabled);
			toggle->setEnabled(info.android.isEmpty());
			top->addWidget(toggle);
			const auto format = !info.flow.isEmpty() ? u"exteraGram · адаптер Qt"_q
				: info.python ? u"exteraGram · Python"_q : QFileInfo(info.path).suffix().toUpper();
			auto meta = QStringList{ format, info.version, info.author };
			meta.removeAll(QString());
			body->addWidget(by_utf8xbot_82408(meta.join(u"  ·  "_q),
				info.loaded ? u"active"_q : u"muted"_q));
			body->addWidget(by_utf8xbot_82408(!info.error.isEmpty() ? info.error.left(640)
				: !info.flow.isEmpty() ? u"Эффекты набора и удаления, частицы, курсор и подсказка. Android-меню заменено настройками Qt."_q
				: info.description.isEmpty() ? info.id : info.description.left(280),
				info.error.isEmpty() ? u"muted"_q : u"error"_q));
			connect(toggle, &QCheckBox::toggled, this, [this, info, toggle](bool enabled) {
				if (enabled && info.flow.isEmpty() && QMessageBox::question(this,
					u"Включение плагина"_q, u"Запустить %1? Плагин выполняется с правами клиента и может читать и отправлять сообщения."_q.arg(info.id),
					QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
					const auto blocker = QSignalBlocker(toggle);
					toggle->setChecked(false);
					return;
				}
				if (!SetEnabled(info.id, enabled)) {
					QMessageBox::warning(this, u"Плагины"_q, u"Не удалось изменить состояние. Проверьте описание ошибки в карточке."_q);
				}
				by_utf8xbot_82409();
			});
			const auto actions = new QHBoxLayout();
			body->addLayout(actions);
			const auto settings = new QPushButton(u"Настройки"_q);
			actions->addWidget(settings);
			connect(settings, &QPushButton::clicked, this, [this, info] {
				if (!info.flow.isEmpty()) {
					by_utf8xbot_82411(info);
				} else {
					const auto path = SettingsPath(info.id);
					File::Launch(QFileInfo::exists(path) ? path : SettingsDirectory());
				}
			});
			const auto more = new QPushButton(u"Подробнее"_q);
			actions->addWidget(more);
			connect(more, &QPushButton::clicked, this, [this, info] {
				auto box = QMessageBox(this);
				box.setWindowTitle(u"О плагине"_q);
				box.setTextFormat(Qt::PlainText);
				box.setText(info.id + u"\n"_q + info.path + u"\n\n"_q + info.description + u"\n"_q + info.error);
				box.exec();
			});
			actions->addStretch();
			if (info.python) {
				const auto remove = new QPushButton(u"Удалить"_q);
				actions->addWidget(remove);
				connect(remove, &QPushButton::clicked, this, [this, info] {
					if (QMessageBox::question(this, u"Удаление"_q,
						u"Удалить файл %1? Настройки сохранятся."_q.arg(QFileInfo(info.path).fileName()),
						QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
					if (!SetEnabled(info.id, false) || !QFile::remove(info.path)) {
						QMessageBox::warning(this, u"Плагины"_q, u"Не удалось удалить файл."_q);
					}
					Reload();
					by_utf8xbot_82409();
				});
			}
		}
		if (!layout->count()) layout->addWidget(by_utf8xbot_82408(List().empty()
			? u"Здесь появятся добавленные плагины. После импорта включите нужные в списке."_q
			: u"По вашему запросу ничего не найдено."_q, u"muted"_q));
		layout->addStretch();
		if (const auto old = _area->takeWidget()) old->deleteLater();
		_area->setWidget(list);
	}

	void by_utf8xbot_82410(const QString &path) {
		const auto file = QFileInfo(path);
		const auto fail = [&](QString message) {
			auto box = QMessageBox(this);
			box.setWindowTitle(u"Импорт плагина"_q);
			box.setTextFormat(Qt::PlainText);
			box.setText(message);
			box.exec();
		};
		if (!file.isFile() || file.isSymLink() || file.suffix() != u"plugin"_q
			|| file.size() <= 0 || file.size() > 64 * 1024 * 1024) {
			return fail(u"Выберите непустой файл .plugin до 64 МБ."_q);
		}
		auto source = QFile(path);
		if (!source.open(QIODevice::ReadOnly)) return fail(source.errorString());
		const auto bytes = source.readAll();
		if (bytes.size() != file.size()) return fail(u"Файл изменился. Откройте его ещё раз."_q);
		const auto info = by_utf8xbot_82407(path);
		if (!info.error.isEmpty()) return fail(info.error);
		if (info.id.isEmpty() || info.id != SanitizeId(info.id)) return fail(u"Недопустимый ID плагина."_q);
		const auto existing = std::find_if(List().begin(), List().end(),
			[&](const auto &plugin) { return plugin.id == info.id; });
		if (existing != List().end() && !existing->python) return fail(u"Этот ID занят библиотекой."_q);
		const auto update = existing != List().end();
		const auto dest = update ? existing->path : QDir(Directory()).filePath(file.fileName());
		if ((!update && QFileInfo::exists(dest)) || QFileInfo(dest).isSymLink()) {
			return fail(u"Имя файла уже занято. Переименуйте файл и повторите импорт."_q);
		}
		auto confirm = QMessageBox(this);
		confirm.setWindowTitle(update ? u"Обновить плагин?"_q : u"Добавить плагин?"_q);
		confirm.setTextFormat(Qt::PlainText);
		confirm.setText(QStringList{ info.name, info.id, info.version, info.author }.join(u"  "_q));
		confirm.setInformativeText((info.flow.isEmpty()
			? u"Python · включение вручную после импорта."_q
			: u"Type Flow · эффекты будут работать через адаптер Qt. Код Android не запускается."_q)
			+ u"\n\n"_q + info.description.left(560));
		confirm.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
		if (confirm.exec() != QMessageBox::Ok) return;
		if (!source.seek(0) || source.readAll() != bytes) return fail(u"Файл изменился. Повторите импорт."_q);
		source.close();
		auto output = QSaveFile(dest);
		if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()
			|| !output.commit()) return fail(output.errorString());
		if (update) SetEnabled(info.id, false);
		Reload();
		_query->setText(info.id);
		_status->setCurrentIndex(0);
		by_utf8xbot_82409();
	}

	void by_utf8xbot_82411(const PluginInfo &info) {
		auto dialog = QDialog(this);
		dialog.setWindowTitle(u"Type Flow · Эффекты набора"_q);
		auto form = new QFormLayout(&dialog);
		form->setSpacing(10);
		const auto path = SettingsPath(info.id);
		auto prefs = ReadJsonObject(path);
		const auto check = [&](QString title, QString key, bool fallback) {
			auto field = new QCheckBox(title);
			field->setChecked(prefs.value(key).toBool(fallback));
			form->addRow(field);
			connect(field, &QCheckBox::toggled, &dialog, [&, key](bool value) { prefs.insert(key, value); });
		};
		const auto choice = [&](QString title, QString key, QStringList names, int fallback) {
			auto field = new QComboBox();
			field->addItems(names);
			field->setCurrentIndex(prefs.value(key).toInt(fallback));
			form->addRow(title, field);
			connect(field, &QComboBox::currentIndexChanged, &dialog, [&, key](int value) { prefs.insert(key, value); });
		};
		const auto line = [&](QString title, QString key, QString hint) {
			auto field = new QLineEdit(prefs.value(key).toString());
			field->setMaxLength(80);
			field->setPlaceholderText(hint);
			form->addRow(title, field);
			connect(field, &QLineEdit::textChanged, &dialog, [&, key](const QString &value) { prefs.insert(key, value); });
		};
		check(u"Анимация набора"_q, u"type_enabled"_q, true);
		auto styles = QStringList();
		for (const auto &name : info.flow.value(u"styles"_q).toArray()) styles.push_back(name.toString());
		choice(u"Движение"_q, u"type_style"_q, styles, 1);
		auto speeds = QStringList();
		for (const auto &ms : info.flow.value(u"durations"_q).toArray()) speeds.push_back(u"%1 мс"_q.arg(ms.toInt()));
		choice(u"Длительность"_q, u"type_speed"_q, speeds, 3);
		check(u"Эффект стирания"_q, u"delete_enabled"_q, true);
		check(u"Частицы"_q, u"particles_enabled"_q, false);
		line(u"Символы"_q, u"particle_custom_symbols"_q, u"✦ ★ •"_q);
		auto count = new QSpinBox();
		count->setRange(1, 5);
		count->setValue(prefs.value(u"particle_count"_q).toInt(3));
		form->addRow(u"Число частиц"_q, count);
		check(u"Скользящий курсор"_q, u"cursor_enabled"_q, true);
		check(u"Шлейф курсора"_q, u"cursor_trail"_q, true);
		line(u"Цвет эффектов"_q, u"cursor_custom_hex"_q, u"#69B9F7"_q);
		line(u"Подсказка в чате"_q, u"hint_custom_text"_q, u"Сообщение"_q);
		auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
		form->addRow(buttons);
		connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		if (dialog.exec() != QDialog::Accepted) return;
		prefs.insert(u"particle_count"_q, count->value());
		auto output = QSaveFile(path);
		const auto bytes = QJsonDocument(prefs).toJson();
		if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
			QMessageBox::warning(this, u"Type Flow"_q, output.errorString());
			return;
		}
		if (info.loaded) Flow::by_utf8xbot_82402(info.flow, prefs);
	}

	QScrollArea *_area = nullptr;
	QLineEdit *_query = nullptr;
	QComboBox *_status = nullptr;
};

}
