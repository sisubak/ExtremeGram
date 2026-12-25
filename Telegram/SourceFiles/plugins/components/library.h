#pragma once

#include "components/interface_box.h"
#include "ui/vertical_list.h"
#include "ui/wrap/slide_wrap.h"
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtGui/QDropEvent>
#include <optional>

namespace Plugins {
namespace {

using namespace Custom::Inline;

#include "plugins/components/type_flow_settings.h"
#include "plugins/components/python_settings.h"

bool UsesOnlyQt(const PluginInfo &info) {
	return Files::UsesQtAdapter(info.flow, info.adapter);
}

QString AdapterDescription(const QString &adapter) {
	if (adapter == u"chess"_q) {
		return u"Шахматный движок и команды работают на Python. Доску можно открыть здесь, в меню чата или командой .chess."_q;
	} else if (adapter == u"command_scanner"_q) {
		return u"Введите точку в начале сообщения, чтобы увидеть команды включённых плагинов. Выбор вставит команду с пробелом. Также доступны ваши команды из RPCommands."_q;
	} else if (adapter == u"no_auto_play"_q) {
		return u"Выберите, когда плеер должен останавливаться после трека, голосового сообщения или кружка."_q;
	} else if (adapter == u"download_eta"_q) {
		return u"При скачивании файла в чате под его названием появятся проценты, скорость и примерное время до завершения. В узких сообщениях строка короче."_q;
	} else if (adapter == u"shareui_dkta_fixed"_q) {
		return u"Desktop уже продолжает скачивание сохранённых вручную файлов при выходе из чата. Здесь можно дополнительно запретить приостановку приложения на время загрузки."_q;
	} else if (adapter == u"dancing_frog"_q) {
		return u"Танцующие лягушки в окне чата. Настройте количество, размер, прозрачность и движение. Версия для Qt работает без звука и загрузок из сети."_q;
	} else if (adapter == u"wpm_test"_q) {
		return u"Проверьте скорость и точность набора. Выберите длительность теста и список слов. Таймер запустится с первой буквы."_q;
	} else if (adapter == u"edit_mode"_q) {
		return u"Меняйте порядок пяти кнопок в заголовке чата и скрывайте ненужные. Редактор Desktop работает только с этими кнопками. Настройки можно сбросить."_q;
	} else if (adapter == u"local_contact_override"_q) {
		return u"Выберите «Локальное имя» в меню чата или профиля. Имя изменится только в списке чатов и заголовке на этом компьютере. Профиль и @username останутся прежними. В режиме маскировки локальные имена скрыты."_q;
	} else if (adapter == u"card_reading"_q) {
		return u"Гадание на 27 картах. Откройте здесь, в меню чата или командой .гадать. На компьютере доступна текстовая версия без загрузки изображений."_q;
	} else if (adapter == u"clicker"_q) {
		return u"Открывайте кликер здесь или из меню чата. Игра использует Python и сохраняет прогресс на этом компьютере."_q;
	} else if (adapter == u"cubes"_q) {
		return u"Бросайте кубики здесь или из меню чата. Интерфейс работает на Qt, без запуска Android-кода."_q;
	} else if (adapter == u"pet"_q) {
		return u"Питомец появится в окне клиента. Движение, реакции и изображения можно настроить после включения. Версия для Qt работает без звука."_q;
	}
	return {};
}

QString SourceRevision(const PluginInfo &info) {
	// Invalid or unsupported sources have no enable digest, but they still
	// need a specific file revision before replacement or removal.
	return info.digest.isEmpty() ? Files::SourceFileRevision(info.path) : info.digest;
}

bool CanEditSource(const PluginInfo &info, const QString &revision) {
	return !revision.isEmpty() && Files::SourceMatches(info.path, revision)
		&& std::any_of(gPlugins.begin(), gPlugins.end(), [&](const auto &current) {
			return current.python && current.path == info.path && current.id == info.id
				&& current.digest == info.digest && current.loaded == info.loaded;
		});
}

void by_utf8xbot_82410(Panel box, QString path, Fn<void(QString)> imported) {
	const auto file = QFileInfo(path);
	if (!file.isFile() || file.isSymLink() || !IsPluginDocument(path, file.size())) {
		box->showToast(u"Выберите файл .plugin или .py размером до 64 МБ."_q);
		return;
	}
	const auto bytes = Files::ReadSource(path);
	if (bytes.isEmpty()) {
		box->showToast(tr::lng_extremegram_plugin_read_failed(tr::now));
		return;
	}
	const auto info = InspectPythonPlugin(path, bytes);
	if (!info.error.isEmpty() || info.id.isEmpty() || !Files::ValidId(info.id)) {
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
	const auto revision = update ? SourceRevision(previous) : QString();
	const auto canWrite = [=] {
		if (update) return CanEditSource(previous, revision);
		return Files::SourceMatches(dest, {})
			&& std::none_of(gPlugins.begin(), gPlugins.end(), [&](const auto &current) {
				return current.id == info.id;
			});
	};
	if (!canWrite()) {
		box->showToast(update ? u"Файл изменился. Перезагрузите список плагинов."_q
			: u"Имя файла уже занято."_q);
		return;
	}
	auto meta = QStringList{ info.id, info.version, info.author };
	meta.removeAll(QString());
	const auto details = meta.join(u" · "_q) + u"\n\n"_q
		+ (!info.adapter.isEmpty() ? AdapterDescription(info.adapter)
			: !info.flow.isEmpty() ? u"Эффекты набора будут работать через адаптер Qt."_q
			: u"Python · включение вручную после импорта."_q)
		+ u"\n\n"_q + info.description.left(560);
	by_utf8xbot_83609(box, info.name.isEmpty() ? info.id : info.name,
		details, update ? u"Обновить"_q : u"Добавить"_q, [=] {
			if (Files::ReadSource(path) != bytes || !canWrite()) {
				box->showToast(u"Файл изменился. Повторите импорт."_q);
				return;
			}
			auto output = QSaveFile(dest);
			if (!Files::WritePrivateFile(output, bytes)) {
				box->showToast(u"Не удалось записать файл плагина."_q);
				return;
			}
			if (!(update ? SetEnabled(previous, false) : ForgetMissingPythonPlugin(info.id))) {
				box->showToast(tr::lng_extremegram_plugin_failed(tr::now));
				return;
			}
			// on_plugin_unload may itself change files. Do not overwrite those changes.
			const auto unchanged = Files::SourceMatches(dest, revision);
			if (!unchanged || !output.commit()) {
				if (previous.loaded && Files::SourceMatches(dest, revision)) {
					SetEnabled(previous, true);
				}
				imported({});
				box->showToast(unchanged ? output.errorString() : u"Файл изменился. Повторите импорт."_q);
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
		if (file.isSymLink() || QFileInfo(file.absolutePath()).isSymLink()) return std::nullopt;
		if (!file.exists()) return QByteArray();
		return Files::ReadFileBytes(path, 65536);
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
			auto lock = QLockFile(path + u".lock"_q);
			if (current == gPlugins.end() || current->enabled || current->loaded
				|| current->digest != info.digest || QFileInfo(QFileInfo(path).absolutePath()).isSymLink()
				|| !lock.tryLock(0) || read() != original) {
				box->showToast(u"Плагин или файл изменился. Откройте настройки заново."_q);
				return;
			}
			if (!Files::SaveSettings(path, document.object())) {
				box->showToast(u"Не удалось записать настройки плагина."_q);
				return;
			}
			box->closeBox();
		});
	}
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
}

void DownloadSettingsBox(Panel box, QString adapter) {
	const auto list = box->verticalLayout();
	const auto original = PythonDownloadSettings(adapter);
	const auto eta = (adapter == u"download_eta"_q);
	by_utf8xbot_83603(box, eta ? u"Прогресс загрузки"_q : u"Фоновые загрузки"_q);
	if (original.isEmpty()) {
		by_utf8xbot_83605(list, u"Плагин отключён. Включите его и откройте настройки заново."_q);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		return;
	}
	const auto toggle = [&](const QString &key, QString label) {
		const auto button = Settings::AddButtonWithIcon(list,
			rpl::single(std::move(label)), st::settingsButtonNoIcon);
		button->setAllowTextLines(2);
		button->toggleOn(rpl::single(original.value(key).toBool()));
		return button.get();
	};
	const auto master = eta
		? toggle(u"enabled"_q, u"Показывать проценты под именем файла"_q)
		: toggle(u"block_sleep_while_downloading"_q, u"Не приостанавливать приложение во время загрузки"_q);
	const auto speed = eta ? toggle(u"show_speed"_q, u"Скорость скачивания"_q) : nullptr;
	const auto remaining = eta ? toggle(u"show_eta"_q, u"Оставшееся время"_q) : nullptr;
	by_utf8xbot_83605(list, eta
		? u"Если отключить проценты, вместо всей строки появится обычный индикатор загрузки."_q
		: u"Запрос действует только во время активной загрузки и зависит от системы. Экран может погаснуть. Расход батареи может увеличиться."_q);
	box->addButton(tr::lng_settings_save(), [=] {
		if (PythonDownloadSettings(adapter) != original) {
			box->showToast(u"Настройки изменились. Откройте их заново."_q);
			return;
		}
		const auto next = eta ? QJsonObject{
			{ u"enabled"_q, master->toggled() },
			{ u"show_speed"_q, speed->toggled() },
			{ u"show_eta"_q, remaining->toggled() },
		} : QJsonObject{ { u"block_sleep_while_downloading"_q, master->toggled() } };
		if (!SavePythonDownloadSettings(adapter, next)) {
			box->showToast(u"Не удалось сохранить настройки загрузки."_q);
			return;
		}
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void AutoPlaySettingsBox(Panel box) {
	by_utf8xbot_83603(box, u"Автовоспроизведение"_q);
	const auto list = box->verticalLayout();
	const auto original = PythonAutoPlaySettings();
	if (original.isEmpty()) {
		by_utf8xbot_83605(list, u"Настройки недоступны. Проверьте, включён ли плагин No Auto Play."_q);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		return;
	}
	const auto trackKey = u"stop_track_autoplay"_q;
	const auto voiceKey = u"stop_voice_autoplay"_q;
	const auto separatedKey = u"stop_separated_voice_only"_q;
	const auto toggle = [&](Custom::Inline::List rows, QString label, const QString &key, bool fallback) {
		const auto button = Settings::AddButtonWithIcon(rows,
			rpl::single(std::move(label)), st::settingsButtonNoIcon);
		button->setAllowTextLines(2);
		button->toggleOn(rpl::single(original.value(key).toBool(fallback)));
		return button;
	};
	Ui::AddSubsectionTitle(list, rpl::single(u"Останавливать воспроизведение"_q));
	const auto tracks = toggle(list, u"После каждого трека"_q, trackKey, true);
	const auto voice = toggle(list, u"После голосового сообщения или кружка"_q, voiceKey, true);
	const auto wrap = list->add(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		list, object_ptr<Ui::VerticalLayout>(list)));
	const auto separated = toggle(wrap->entity(),
		u"Делать исключение для соседних сообщений"_q, separatedKey, false);
	by_utf8xbot_83605(wrap->entity(),
		u"Голосовые и кружки будут играть подряд, если между ними нет других сообщений."_q);
	wrap->toggleOn(voice->toggledValue());
	wrap->finishAnimating();
	box->addButton(tr::lng_settings_save(), [=] {
		if (PythonAutoPlaySettings() != original) {
			box->showToast(u"Настройки изменились. Откройте их заново."_q);
			return;
		}
		if (!SavePythonAutoPlaySettings({
				{ trackKey, tracks->toggled() },
				{ voiceKey, voice->toggled() },
				{ separatedKey, separated->toggled() },
			})) {
			box->showToast(u"Не удалось сохранить настройки воспроизведения."_q);
			return;
		}
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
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
	auto meta = QStringList{ UsesOnlyQt(info) ? u"exteraGram · Qt"_q
		: !info.adapter.isEmpty() ? u"Python · Qt"_q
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
					const auto current = std::find_if(gPlugins.begin(), gPlugins.end(),
						[&](const auto &item) { return item.path == info.path; });
					box->showToast((current != gPlugins.end() && !current->error.isEmpty())
						? current->error.left(320) : tr::lng_extremegram_plugin_failed(tr::now));
				}
				refresh();
				box->closeBox();
			};
			if (info.enabled || UsesOnlyQt(info)) {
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
		: !info.adapter.isEmpty() ? AdapterDescription(info.adapter) : info.description);
	if (info.loaded && (info.adapter == u"download_eta"_q || info.adapter == u"shareui_dkta_fixed"_q)) {
		by_utf8xbot_83604(list, u"Настройки загрузки"_q, &st::menuIconSettings, [=] {
			box->getDelegate()->show(Box(DownloadSettingsBox, info.adapter));
		});
	} else if (info.loaded && info.adapter == u"no_auto_play"_q) {
		by_utf8xbot_83604(list, u"Настройки воспроизведения"_q, &st::menuIconSettings, [=] {
			box->getDelegate()->show(Box(AutoPlaySettingsBox));
		});
	} else if (info.loaded && !info.adapter.isEmpty() && info.adapter != u"command_scanner"_q
			&& info.adapter != u"local_contact_override"_q) {
		const auto pet = (info.adapter == u"pet"_q || info.adapter == u"dancing_frog"_q);
		const auto label = info.adapter == u"dancing_frog"_q ? u"Настроить лягушек"_q
			: info.adapter == u"edit_mode"_q ? u"Настроить панель чата"_q
			: pet ? u"Настроить питомца"_q
			: info.adapter == u"wpm_test"_q ? u"Открыть тест"_q
			: info.adapter == u"card_reading"_q ? u"Гадать"_q
			: info.adapter == u"clicker"_q ? u"Открыть кликер"_q
			: info.adapter == u"chess"_q ? u"Открыть шахматы"_q : u"Бросить кубики"_q;
		by_utf8xbot_83604(list, label, pet ? &st::menuIconSettings : &st::menuIconEgAddons, [=] {
			box->closeBox();
			crl::on_main([id = info.id] { ShowPythonAdapter(id); });
		});
	}
	const auto configurable = info.android.isEmpty() && Files::ValidId(info.id);
	// A malformed file prevents loading, so the adapter UI cannot repair it.
	const auto repair = configurable && !info.loaded && !info.enabled
		&& !Files::ReadSettingsChecked(SettingsPath(info.id));
	if (configurable && (repair || info.adapter.isEmpty() || info.adapter == u"chess"_q)) {
		const auto label = repair ? u"Исправить настройки JSON"_q : u"Настройки"_q;
		by_utf8xbot_83604(list, label, &st::menuIconSettings, [=] {
			if (!repair && !info.flow.isEmpty()) {
				box->getDelegate()->show(Box(by_utf8xbot_82411, info));
				return;
			}
			if (info.python && info.loaded) {
				const auto page = PythonSettings(info.id, { { u"action"_q, u"open"_q } });
				if (page.contains(u"error"_q)) {
					box->showToast(page.value(u"error"_q).toString());
					return;
				}
				if (!page.value(u"rows"_q).toArray().isEmpty()) {
					const auto title = info.name.isEmpty() ? info.id : info.name;
					box->getDelegate()->show(Box(DesktopSettingsBox, info.id, title, page, 0));
					return;
				}
				(void)PythonSettings(info.id, {
					{ u"action"_q, u"close"_q }, { u"page"_q, page.value(u"page"_q) },
				});
			}
			box->getDelegate()->show(Box(by_utf8xbot_83612, info));
		});
	}
	by_utf8xbot_83605(list, info.id.isEmpty()
		? info.path
		: info.id + u"\n"_q + info.path);
	if (info.python) {
		by_utf8xbot_83604(list, u"Удалить плагин"_q, &st::menuIconDelete, [=] {
			const auto revision = SourceRevision(info);
			by_utf8xbot_83609(box, u"Удалить плагин?"_q,
				u"Файл %1 будет удалён. Настройки сохранятся."_q.arg(QFileInfo(info.path).fileName()),
				u"Удалить"_q, [=] {
					if (!CanEditSource(info, revision)) {
						box->showToast(u"Файл или плагин изменился. Перезагрузите список плагинов."_q);
						return;
					}
					if (!SetEnabled(info, false)) {
						box->showToast(tr::lng_extremegram_plugin_failed(tr::now));
						return;
					}
					if (!Files::SourceMatches(info.path, revision) || !QFile::remove(info.path)) {
						if (info.loaded && Files::SourceMatches(info.path, revision)) {
							SetEnabled(info, true);
						}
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
		if (id.isEmpty()) {
			refresh();
			return;
		}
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
		by_utf8xbot_83604(layout, u"Добавить файл .plugin или .py"_q, &st::menuIconAddToFolder, [=] {
			FileDialog::GetOpenPath(box.get(), tr::lng_extremegram_plugin_import(tr::now),
				u"exteraGram / Python (*.plugin *.py)"_q, crl::guard(box, [=](FileDialog::OpenResult &&result) {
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
			if (!Files::IsSourceFile(path)) return Result::Continue;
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
