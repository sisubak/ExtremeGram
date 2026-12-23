#pragma once

#include "components/interface_box.h"
#include <QtCore/QMimeData>
#include <QtCore/QSaveFile>
#include <QtGui/QDropEvent>
#include <optional>

namespace Plugins {
namespace {

using namespace Custom::Inline;

void by_utf8xbot_82411(Panel box, PluginInfo info) {
	by_utf8xbot_83603(box, u"Type Flow"_q);
	const auto path = SettingsPath(info.id);
	const auto prefs = ReadJsonObject(path);
	const auto result = std::make_shared<QJsonObject>(prefs);
	const auto check = [=](QString title, QString key, bool fallback) {
		const auto state = box->lifetime().make_state<rpl::variable<bool>>(
			prefs.value(key).toBool(fallback));
		by_utf8xbot_83608(box, title, state);
		state->value() | rpl::on_next([=](bool value) {
			result->insert(key, value);
		}, box->lifetime());
	};
	const auto choose = [=](QString title, QString key, QStringList names, int fallback, int offset = 0) {
		if (names.isEmpty()) return;
		const auto state = box->lifetime().make_state<rpl::variable<int>>(
			std::clamp(prefs.value(key).toInt(fallback) - offset, 0, int(names.size()) - 1));
		by_utf8xbot_83607(box, title, names, state);
		state->value() | rpl::on_next([=](int value) {
			result->insert(key, value + offset);
		}, box->lifetime());
	};
	const auto input = [=](QString title, QString key) {
		const auto field = by_utf8xbot_83606(box, title, prefs.value(key).toString());
		field->setMaxLength(80);
		field->changes() | rpl::on_next([=] {
			result->insert(key, field->getLastText());
		}, field->lifetime());
		return field;
	};
	check(u"Анимация набора"_q, u"type_enabled"_q, true);
	auto styles = QStringList();
	for (const auto &name : info.flow.value(u"styles"_q).toArray()) styles.push_back(name.toString());
	choose(u"Движение"_q, u"type_style"_q, styles, 1);
	auto speeds = QStringList();
	for (const auto &ms : info.flow.value(u"durations"_q).toArray()) speeds.push_back(u"%1 мс"_q.arg(ms.toInt()));
	choose(u"Длительность"_q, u"type_speed"_q, speeds, 3);
	check(u"Эффект стирания"_q, u"delete_enabled"_q, true);
	check(u"Частицы"_q, u"particles_enabled"_q, false);
	choose(u"Число частиц"_q, u"particle_count"_q, { u"1"_q, u"2"_q, u"3"_q, u"4"_q, u"5"_q }, 3, 1);
	input(u"Символы через пробел"_q, u"particle_custom_symbols"_q);
	check(u"Скользящий курсор"_q, u"cursor_enabled"_q, true);
	check(u"Шлейф курсора"_q, u"cursor_trail"_q, true);
	const auto color = input(u"Цвет эффектов, например #69B9F7"_q, u"cursor_custom_hex"_q);
	input(u"Подсказка в чате"_q, u"hint_custom_text"_q);
	box->addButton(tr::lng_settings_save(), [=] {
		const auto hex = color->getLastText().trimmed();
		if (!hex.isEmpty() && !QColor(hex).isValid()) {
			color->showError();
			return;
		}
		result->insert(u"cursor_custom_hex"_q, hex);
		auto output = QSaveFile(path);
		const auto bytes = QJsonDocument(*result).toJson();
		if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
			box->showToast(output.errorString());
			return;
		}
		if (info.loaded) Flow::by_utf8xbot_82402(info.flow, *result);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void by_utf8xbot_82410(Panel box, QString path, Fn<void(QString)> imported) {
	const auto file = QFileInfo(path);
	if (!file.isFile() || file.isSymLink() || file.suffix().toLower() != u"plugin"_q
		|| file.size() <= 0 || file.size() > Files::kMaxSourceBytes) {
		box->showToast(u"Выберите файл .plugin размером до 64 МБ."_q);
		return;
	}
	const auto bytes = Files::ReadSource(path);
	if (bytes.isEmpty()) {
		box->showToast(tr::lng_extremegram_plugin_read_failed(tr::now));
		return;
	}
	const auto info = InspectPythonPlugin(path, bytes);
	if (!info.error.isEmpty() || info.id.isEmpty() || info.id.startsWith(u"."_q) || info.id != SanitizeId(info.id)) {
		box->showToast(info.error.isEmpty() ? u"Недопустимый ID плагина."_q : info.error.left(240));
		return;
	}
	const auto existing = std::find_if(gPlugins.begin(), gPlugins.end(),
		[&](const auto &plugin) { return plugin.id == info.id; });
	const auto update = existing != gPlugins.end();
	if (update && !existing->python) {
		box->showToast(u"Этот ID занят библиотекой."_q);
		return;
	}
	const auto previous = update ? *existing : PluginInfo();
	const auto dest = update ? previous.path : QDir(Directory()).filePath(info.id + u".plugin"_q);
	if ((!update && QFileInfo::exists(dest)) || QFileInfo(dest).isSymLink()) {
		box->showToast(u"Имя файла уже занято."_q);
		return;
	}
	auto meta = QStringList{ info.id, info.version, info.author };
	meta.removeAll(QString());
	const auto details = meta.join(u" · "_q) + u"\n\n"_q
		+ (info.flow.isEmpty() ? u"Python · включение вручную после импорта."_q
			: u"Эффекты набора будут работать через адаптер Qt."_q)
		+ u"\n\n"_q + info.description.left(560);
	by_utf8xbot_83609(box, info.name.isEmpty() ? info.id : info.name,
		details, update ? u"Обновить"_q : u"Добавить"_q, [=] {
			if (Files::ReadSource(path) != bytes
				|| QFileInfo(dest).isSymLink() || (!update && QFileInfo::exists(dest))) {
				box->showToast(u"Файл изменился. Повторите импорт."_q);
				return;
			}
			auto output = QSaveFile(dest);
			if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()) {
				box->showToast(output.errorString());
				return;
			}
			if (update && !SetEnabled(previous, false)) {
				box->showToast(tr::lng_extremegram_plugin_failed(tr::now));
				return;
			}
			if (!output.commit()) {
				box->showToast(output.errorString());
				return;
			}
			Reload();
			imported(info.id);
		});
}

void by_utf8xbot_83612(Panel box, PluginInfo info) {
	by_utf8xbot_83603(box, info.name.isEmpty() ? info.id : info.name);
	const auto path = SettingsPath(info.id);
	const auto read = [=]() -> std::optional<QByteArray> {
		const auto file = QFileInfo(path);
		if (file.isSymLink()) return std::nullopt;
		if (!file.exists()) return QByteArray();
		auto input = QFile(path);
		if (!file.isFile() || !input.open(QIODevice::ReadOnly)) return std::nullopt;
		const auto bytes = input.read(65537);
		if (bytes.size() > 65536 || !input.atEnd() || input.error() != QFileDevice::NoError) {
			return std::nullopt;
		}
		return bytes;
	};
	const auto original = read();
	const auto list = box->verticalLayout();
	if (!original) {
		by_utf8xbot_83605(list, u"Файл недоступен или больше 64 КБ."_q);
	} else if (info.enabled || info.loaded) {
		by_utf8xbot_83605(list, u"Для изменения параметров выключите плагин. Новые значения вступят в силу при включении."_q);
	} else {
		by_utf8xbot_83605(list, u"Параметры в формате JSON. Изменения вступят в силу при включении плагина."_q);
		const auto field = box->addRow(object_ptr<Ui::InputField>(box,
			st::defaultInputField, Ui::InputField::Mode::MultiLine,
			rpl::single(u"Параметры"_q), original->isEmpty() ? u"{}"_q : QString::fromUtf8(*original)));
		field->setMaxHeight(style::ConvertScale(250));
		box->addButton(tr::lng_settings_save(), [=] {
			const auto bytes = field->getLastText().toUtf8();
			auto error = QJsonParseError();
			const auto document = QJsonDocument::fromJson(bytes, &error);
			if (!document.isObject() || bytes.size() > 65536) {
				field->showError();
				box->showToast(error.error != QJsonParseError::NoError
					? error.errorString() : u"Нужен JSON-объект до 64 КБ."_q);
				return;
			}
			const auto current = std::find_if(gPlugins.begin(), gPlugins.end(),
				[&](const auto &item) { return item.id == info.id && item.path == info.path; });
			if (current == gPlugins.end() || current->enabled || current->loaded || read() != original) {
				box->showToast(u"Плагин или файл изменился. Откройте настройки заново."_q);
				return;
			}
			auto output = QSaveFile(path);
			if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
				box->showToast(output.errorString());
				return;
			}
			box->closeBox();
		});
	}
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
}

void by_utf8xbot_83610(Panel box, PluginInfo info, Fn<void()> refresh) {
	const auto list = box->verticalLayout();
	if (!info.python && !info.enabled) {
		const auto digest = Files::LibraryDigest(info.path);
		if (!info.digest.isEmpty() && info.digest != digest) {
			const auto path = info.path;
			info = PluginInfo();
			info.path = path;
			info.name = QFileInfo(path).fileName();
			info.error = tr::lng_extremegram_plugin_changed(tr::now);
		}
		info.digest = digest;
		if (digest.isEmpty()) {
			info.error = tr::lng_extremegram_plugin_read_failed(tr::now);
		}
	}
	by_utf8xbot_83603(box, info.name.isEmpty() ? info.id : info.name);
	auto meta = QStringList{ !info.flow.isEmpty() ? u"exteraGram · Qt"_q
		: info.python ? u"Python"_q : QFileInfo(info.path).suffix().toUpper(),
		info.version, info.author };
	meta.removeAll(QString());
	by_utf8xbot_83605(list, meta.join(u" · "_q));
	if (!info.python && info.id.isEmpty()) {
		by_utf8xbot_83605(list, tr::lng_extremegram_plugin_unverified(tr::now));
	}
	if (info.android.isEmpty() && !info.digest.isEmpty()) {
		const auto button = Settings::AddButtonWithIcon(list,
			tr::lng_extremegram_plugin_enable(), st::settingsButtonNoIcon);
		button->toggleOn(rpl::single(info.enabled), true);
		button->setClickedCallback([=] {
			const auto change = [=] {
				if (!SetEnabled(info, !info.enabled)) {
					box->showToast(tr::lng_extremegram_plugin_failed(tr::now));
				}
				refresh();
				box->closeBox();
			};
			if (info.enabled || !info.flow.isEmpty()) {
				change();
			} else {
				by_utf8xbot_83609(box, tr::lng_extremegram_plugin_enable(tr::now),
					tr::lng_extremegram_plugin_trust(tr::now)
						+ u"\n\n"_q + QFileInfo(info.path).fileName()
						+ u"\nSHA-256\n"_q + info.digest,
					u"Включить"_q, change);
			}
		});
	}
	by_utf8xbot_83605(list, info.error);
	by_utf8xbot_83605(list, !info.flow.isEmpty()
		? u"Набор и стирание текста, частицы, курсор и подсказка. Эффекты можно настроить здесь."_q
		: info.description);
	if (info.android.isEmpty() && !info.id.isEmpty()) {
		by_utf8xbot_83604(list, u"Настройки"_q, &st::menuIconSettings, [=] {
			if (!info.flow.isEmpty()) {
				box->getDelegate()->show(Box(by_utf8xbot_82411, info));
			} else {
				box->getDelegate()->show(Box(by_utf8xbot_83612, info));
			}
		});
	}
	by_utf8xbot_83605(list, info.id.isEmpty()
		? info.path
		: info.id + u"\n"_q + info.path);
	if (info.python) {
		by_utf8xbot_83604(list, u"Удалить плагин"_q, &st::menuIconDelete, [=] {
			by_utf8xbot_83609(box, u"Удалить плагин?"_q,
				u"Файл %1 будет удалён. Настройки сохранятся."_q.arg(QFileInfo(info.path).fileName()),
				u"Удалить"_q, [=] {
					if (!SetEnabled(info, false) || !QFile::remove(info.path)) {
						box->showToast(u"Не удалось удалить файл."_q);
					}
					Reload();
					refresh();
					box->closeBox();
				});
		});
	}
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
}

void by_utf8xbot_83611(Panel box, QString importPath) {
	by_utf8xbot_83603(box, tr::lng_extremegram_plugins(tr::now));
	const auto layout = box->verticalLayout();
	const auto search = by_utf8xbot_83606(box, u"Название, автор или ID"_q);
	const auto filter = box->lifetime().make_state<rpl::variable<int>>(0);
	by_utf8xbot_83607(box, u"Показывать"_q,
		{ u"Все плагины"_q, u"Активные"_q, u"Выключенные"_q, u"С ошибкой"_q }, filter);
	auto content = object_ptr<Ui::VerticalLayout>(box);
	const auto rows = content.data();
	const auto refresh = crl::guard(box, [=] {
		rows->clear();
		auto count = 0;
		const auto mode = filter->current();
		const auto query = search->getLastText().trimmed();
		for (const auto &info : gPlugins) {
			const auto name = info.name.isEmpty() ? info.id : info.name;
			if ((mode == 1 && !info.loaded) || (mode == 2 && info.enabled)
				|| (mode == 3 && info.error.isEmpty())
				|| !(name + u" "_q + info.author + u" "_q + info.id).contains(query, Qt::CaseInsensitive)) continue;
			++count;
			const auto status = !info.error.isEmpty() ? u"Ошибка"_q
				: info.loaded ? u"Активен"_q : u"Выкл"_q;
			const auto row = Settings::AddButtonWithLabel(rows, rpl::single(name),
				rpl::single(status), st::settingsButton, {
					!info.flow.isEmpty() ? &st::menuIconEgFlow : &st::menuIconEgAddons });
			row->setAllowTextLines(2);
			row->setClickedCallback([=] {
				box->getDelegate()->show(Box(by_utf8xbot_83610, info, Fn<void()>(crl::guard(box, [=] {
					filter->force_assign(filter->current());
				}))));
			});
		}
		if (!count) by_utf8xbot_83605(rows, gPlugins.empty()
			? u"Здесь появятся установленные плагины."_q : u"Ничего не найдено."_q);
	});
	const auto imported = crl::guard(box, [=](QString id) {
		search->setText(id);
		*filter = 0;
		refresh();
		const auto found = std::find_if(gPlugins.begin(), gPlugins.end(),
			[&](const auto &info) { return info.id == id; });
		if (found != gPlugins.end()) {
			box->getDelegate()->show(Box(by_utf8xbot_83610, PluginInfo(*found), Fn<void()>(refresh)));
		} else {
			box->showToast(u"Не удалось загрузить добавленный плагин."_q);
		}
	});
	search->changes() | rpl::on_next([=] { refresh(); }, search->lifetime());
	filter->value() | rpl::on_next([=](int) { refresh(); }, box->lifetime());
	if (PythonAvailable()) {
		if (!importPath.isEmpty()) {
			crl::on_main(box, [=] { by_utf8xbot_82410(box, importPath, imported); });
		}
		by_utf8xbot_83604(layout, u"Добавить файл .plugin"_q, &st::menuIconAddToFolder, [=] {
			FileDialog::GetOpenPath(box.get(), tr::lng_extremegram_plugin_import(tr::now),
				u"exteraGram (*.plugin)"_q, crl::guard(box, [=](FileDialog::OpenResult &&result) {
					if (!result.paths.isEmpty()) by_utf8xbot_82410(box, result.paths.front(), imported);
				}));
		});
		by_utf8xbot_83605(layout, u"Перетащите файл сюда или выберите «Добавить плагин» в меню документа в чате. Перед установкой проверим совместимость."_q);
		box->setAcceptDrops(true);
		base::install_event_filter(box, [=](not_null<QEvent*> event) {
			using Result = base::EventFilterResult;
			if (event->type() != QEvent::DragEnter && event->type() != QEvent::Drop) return Result::Continue;
			const auto drop = static_cast<QDropEvent*>(event.get());
			const auto urls = drop->mimeData()->urls();
			if (urls.size() != 1 || !urls.front().isLocalFile()) return Result::Continue;
			const auto path = urls.front().toLocalFile();
			if (!path.endsWith(u".plugin"_q, Qt::CaseInsensitive)) return Result::Continue;
			drop->setDropAction(Qt::CopyAction);
			drop->accept();
			if (event->type() == QEvent::Drop) by_utf8xbot_82410(box, path, imported);
			return Result::Cancel;
		});
	}
	box->addRow(std::move(content), style::margins());
	by_utf8xbot_83604(layout, u"exteraStore"_q, &st::menuIconEgStore,
		[] { File::OpenUrl(u"https://exterastore.app/"_q); });
	by_utf8xbot_83604(layout, u"Папка плагинов"_q, &st::menuIconShowInFolder,
		[] { File::Launch(Directory()); });
	by_utf8xbot_83604(layout, u"Перезагрузить плагины"_q, &st::menuIconRestore, [=] {
		Reload();
		refresh();
		box->showToast(tr::lng_extremegram_plugins_reloaded(tr::now));
	});
	box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
}

}
}
