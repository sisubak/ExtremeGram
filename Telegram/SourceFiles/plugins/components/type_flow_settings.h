#pragma once

#include "plugins/components/type_flow_presets.h"

QStringList FlowParticleNames() {
	return {
		u"Копия буквы"_q, u"Снежинки"_q, u"Искры"_q, u"Сердечки"_q,
		u"Точки"_q, u"Фигуры"_q, u"Код"_q, u"Ноты"_q, u"Свои символы"_q,
	};
}

QStringList FlowCursorNames() {
	return {
		u"Подчёркивание"_q, u"Капсула"_q, u"Тонкая линия"_q, u"Полоса"_q,
		u"Блок"_q, u"Рамка"_q, u"Точка"_q, u"Ромб"_q, u"Наклонная линия"_q,
		u"Надчёркивание"_q,
	};
}

QString FlowPresetLabel(int index, const QJsonObject &entry, const QStringList &styles) {
	if (entry.isEmpty()) return u"%1. Сохранить текущие настройки…"_q.arg(index + 1);
	const auto data = entry.value(u"data"_q).toObject();
	auto summary = QStringList();
	if (data.value(u"type_enabled"_q).toBool()) {
		summary.push_back(styles.value(data.value(u"type_style"_q).toInt()));
	}
	if (data.value(u"particles_enabled"_q).toBool()) {
		summary.push_back(FlowParticleNames().value(data.value(u"particle_type"_q).toInt()));
	}
	if (data.value(u"cursor_enabled"_q).toBool()) {
		summary.push_back(FlowCursorNames().value(data.value(u"cursor_style"_q).toInt()));
	}
	return u"%1. %2 %3%4"_q.arg(index + 1).arg(entry.value(u"icon"_q).toString(),
		entry.value(u"name"_q).toString(), summary.isEmpty() ? QString() : u"\n"_q + summary.join(u" • "_q));
}

void FlowPresetEditor(Panel editor, int index, const QJsonObject &entry,
		const QJsonObject &settings, Fn<void(QJsonValue)> change, Fn<void()> apply) {
	const auto occupied = !entry.isEmpty();
	const auto name = entry.value(u"name"_q).toString(FlowPresets::DefaultName(index));
	by_utf8xbot_83603(editor, occupied ? name : u"Новый пресет"_q);
	if (occupied) {
		by_utf8xbot_83604(editor->verticalLayout(), u"Применить пресет"_q, &st::menuIconEgFlow, [=] {
			apply();
			editor->closeBox();
		});
		by_utf8xbot_83604(editor->verticalLayout(), u"Удалить пресет"_q, &st::menuIconDelete, [=] {
			by_utf8xbot_83609(editor, u"Удалить пресет?"_q,
				u"Пресет «%1» будет удалён при сохранении настроек Type Flow."_q.arg(name),
				u"Удалить"_q, [=] {
					change(QJsonValue::Null);
					editor->closeBox();
				});
		});
		by_utf8xbot_83605(editor->verticalLayout(),
			u"Кнопка «Заменить» запишет в этот пресет текущие настройки Type Flow."_q);
	}
	const auto field = by_utf8xbot_83606(editor, u"Название пресета"_q, name);
	field->setMaxLength(FlowPresets::kNameLimit);
	const auto icons = FlowPresets::Icons();
	const auto icon = editor->lifetime().make_state<rpl::variable<int>>(
		std::max(0, int(icons.indexOf(entry.value(u"icon"_q).toString()))));
	by_utf8xbot_83607(editor, u"Значок"_q, icons, icon);
	editor->addButton(rpl::single(occupied ? u"Заменить"_q : u"Создать"_q), [=] {
		const auto hex = FlowPresets::CursorColor(settings.value(u"cursor_custom_hex"_q).toString());
		if (!hex.isEmpty() && !QColor(hex).isValid()) {
			editor->showToast(u"Исправьте цвет курсора в настройках Type Flow."_q);
			return;
		}
		change(FlowPresets::Entry(index, field->getLastText(), icons.value(icon->current()), settings));
		editor->closeBox();
	});
	editor->addButton(tr::lng_cancel(), [=] { editor->closeBox(); });
}

void SetupFlowPresets(Panel box, std::shared_ptr<QJsonObject> result,
		const QStringList &styles, rpl::event_stream<QJsonObject> *apply) {
	const auto presets = box->lifetime().make_state<rpl::variable<QJsonArray>>(
		FlowPresets::Read(*result));
	const auto button = Settings::AddButtonWithLabel(box->verticalLayout(),
		rpl::single(u"Мои пресеты"_q), presets->value() | rpl::map([](const QJsonArray &items) {
			auto count = 0;
			for (const auto &item : items) count += item.isObject();
			return u"%1 из %2"_q.arg(count).arg(FlowPresets::kCount);
		}), st::settingsButton, { &st::menuIconSavedMessages });
	button->setClickedCallback([=] {
		box->getDelegate()->show(Box([=](Panel manager) {
			by_utf8xbot_83603(manager, u"Мои пресеты"_q);
			by_utf8xbot_83605(manager->verticalLayout(),
				u"Выберите пресет или свободное место. Чтобы сохранить изменения, нажмите «Сохранить» в Type Flow."_q);
			for (auto i = 0; i != FlowPresets::kCount; ++i) {
				const auto row = Settings::AddButtonWithIcon(manager->verticalLayout(),
					presets->value() | rpl::map([=](const QJsonArray &items) {
						return FlowPresetLabel(i, items.at(i).toObject(), styles);
					}), st::settingsButtonNoIcon);
				row->setAllowTextLines(2);
				row->setClickedCallback(crl::guard(box, [=] {
					const auto entry = presets->current().at(i).toObject();
					const auto change = crl::guard(box, [=](QJsonValue value) {
						auto updated = presets->current();
						updated.replace(i, value);
						FlowPresets::Write(*result, updated);
						*presets = std::move(updated);
					});
					const auto use = crl::guard(box, [=] {
						apply->fire_copy(entry.value(u"data"_q).toObject());
						crl::on_main(manager, [=] { manager->closeBox(); });
					});
					manager->getDelegate()->show(Box([=](Panel editor) {
						FlowPresetEditor(editor, i, entry, *result, change, crl::guard(manager, use));
					}));
				}));
			}
			manager->addButton(rpl::single(u"Готово"_q), [=] { manager->closeBox(); });
		}));
	});
}

struct FlowStyleChoice {
	QString key;
	QString title;
	QStringList names;
};

void FlowMixBox(Panel preview, QString title, Flow::StyleMix mix,
		const std::vector<FlowStyleChoice> &choices, const QJsonObject &settings,
		Fn<void(const QJsonObject&)> apply) {
	by_utf8xbot_83603(preview, std::move(title));
	const auto summary = preview->addRow(object_ptr<Ui::FlatLabel>(preview, st::defaultFlatLabel));
	summary->setBreakEverywhere(true);
	const auto current = preview->lifetime().make_state<QJsonObject>(settings);
	const auto shuffle = [=] {
		*current = Flow::RandomStyles(*current, mix);
		auto lines = QStringList();
		for (const auto &choice : choices) {
			if (current->contains(choice.key)) {
				lines.push_back(u"%1 — %2"_q.arg(choice.title,
					choice.names.value(current->value(choice.key).toInt())));
			}
		}
		summary->setText(lines.join(QChar(u'\n')));
	};
	shuffle();
	by_utf8xbot_83604(preview->verticalLayout(), u"Ещё раз"_q, &st::menuIconCraftTraits, shuffle);
	by_utf8xbot_83605(preview->verticalLayout(),
		u"Скорость, число частиц и включённые эффекты останутся прежними."_q);
	preview->addButton(rpl::single(u"Применить"_q), [=] {
		apply(*current);
		preview->closeBox();
	});
	preview->addButton(tr::lng_cancel(), [=] { preview->closeBox(); });
}

void by_utf8xbot_82411(Panel box, PluginInfo info) {
	by_utf8xbot_83603(box, u"Type Flow"_q);
	const auto path = SettingsPath(info.id);
	const auto original = Files::ReadSettingsChecked(path);
	if (!original) {
		by_utf8xbot_83605(box->verticalLayout(),
			u"Не удалось прочитать настройки Type Flow. Проверьте доступ к файлу и его содержимое. Настройки и пресеты остались без изменений."_q);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		return;
	}
	const auto prefs = *original;
	const auto result = std::make_shared<QJsonObject>(prefs);
	const auto apply = box->lifetime().make_state<rpl::event_stream<QJsonObject>>();
	const auto choices = box->lifetime().make_state<std::vector<FlowStyleChoice>>();
	const auto mixButton = [=](QString title, Flow::StyleMix mix) {
		by_utf8xbot_83604(box->verticalLayout(), title, &st::menuIconCraftTraits, [=] {
			box->getDelegate()->show(Box([=](Panel preview) {
				FlowMixBox(preview, title, mix, *choices, *result,
					crl::guard(box, [=](const QJsonObject &data) { apply->fire_copy(data); }));
			}));
		});
	};
	auto styles = QStringList();
	for (const auto &name : info.flow.value(u"styles"_q).toArray()) styles.push_back(name.toString());
	SetupFlowPresets(box, result, styles, apply);
	mixButton(u"Случайный микс эффектов"_q, Flow::StyleMix::All);
	const auto check = [=](QString title, QString key, bool fallback) {
		const auto state = box->lifetime().make_state<rpl::variable<bool>>(
			prefs.value(key).toBool(fallback));
		by_utf8xbot_83608(box, title, state);
		apply->events() | rpl::on_next([=](const QJsonObject &data) {
			if (data.contains(key)) *state = data.value(key).toBool(fallback);
		}, box->lifetime());
		state->value() | rpl::on_next([=](bool value) {
			result->insert(key, value);
		}, box->lifetime());
	};
	const auto choose = [=](QString title, QString key, QStringList names, int fallback, int offset = 0) {
		if (names.isEmpty()) return;
		choices->push_back({ key, title, names });
		const auto high = offset + int(names.size()) - 1;
		const auto index = [=](const QJsonObject &data) {
			return std::clamp(data.value(key).toInt(fallback), offset, high) - offset;
		};
		const auto state = box->lifetime().make_state<rpl::variable<int>>(index(prefs));
		by_utf8xbot_83607(box, title, names, state);
		apply->events() | rpl::on_next([=](const QJsonObject &data) {
			if (data.contains(key)) *state = index(data);
		}, box->lifetime());
		state->value() | rpl::on_next([=](int value) {
			result->insert(key, value + offset);
		}, box->lifetime());
	};
	const auto input = [=](QString title, QString key) {
		const auto field = by_utf8xbot_83606(box, title, prefs.value(key).toString());
		field->setMaxLength(FlowPresets::kTextLimit);
		result->insert(key, field->getLastText());
		const auto loading = field->lifetime().make_state<bool>(false);
		apply->events() | rpl::on_next([=](const QJsonObject &data) {
			if (!data.contains(key)) return;
			*loading = true;
			field->setText(data.value(key).toString());
			result->insert(key, field->getLastText());
			*loading = false;
		}, field->lifetime());
		field->changes() | rpl::on_next([=] {
			const auto text = field->getLastText();
			if (*loading || result->value(key).toString() == text) return;
			result->insert(key, text);
			const auto changes = FlowPresets::CustomSelection(key, text);
			if (!changes.isEmpty()) apply->fire_copy(changes);
		}, field->lifetime());
		return field;
	};
	const auto section = [=](QString title) {
		by_utf8xbot_83605(box->verticalLayout(), std::move(title));
	};
	section(u"Ввод и удаление"_q);
	check(u"Анимация набора"_q, u"type_enabled"_q, true);
	choose(u"Движение"_q, u"type_style"_q, styles, 1);
	auto speeds = QStringList();
	for (const auto &ms : info.flow.value(u"durations"_q).toArray()) speeds.push_back(u"%1 мс"_q.arg(ms.toInt()));
	choose(u"Длительность"_q, u"type_speed"_q, speeds, 3);
	check(u"Эффект стирания"_q, u"delete_enabled"_q, true);
	choose(u"При удалении"_q, u"delete_style"_q, {
		u"Разлёт"_q, u"Осыпание"_q, u"Испарение"_q, u"Сжатие"_q,
		u"Фонтан"_q, u"Сдвиг влево"_q }, 0);
	section(u"Частицы"_q);
	check(u"Показывать частицы"_q, u"particles_enabled"_q, false);
	mixButton(u"Случайные частицы"_q, Flow::StyleMix::Particles);
	choose(u"Когда показывать"_q, u"particle_trigger"_q, {
		u"При вводе"_q, u"При вводе и удалении"_q, u"При удалении"_q }, 1);
	choose(u"Вид частиц"_q, u"particle_type"_q, FlowParticleNames(),
		prefs.value(u"particle_custom_symbols"_q).toString().trimmed().isEmpty() ? 2 : 8);
	input(u"Свои символы подряд или через пробел"_q, u"particle_custom_symbols"_q);
	choose(u"Траектория"_q, u"particle_move"_q, {
		u"Салют"_q, u"Фонтан"_q, u"Снегопад"_q, u"Парение"_q }, 0);
	choose(u"Цвет частиц"_q, u"particle_color"_q, {
		u"Акцент темы"_q, u"Цвет текста"_q, u"Радуга"_q }, 0);
	choose(u"Число частиц"_q, u"particle_count"_q, { u"1"_q, u"2"_q, u"3"_q, u"4"_q, u"5"_q }, 3, 1);
	section(u"Курсор"_q);
	check(u"Скользящий курсор"_q, u"cursor_enabled"_q, true);
	mixButton(u"Случайный курсор"_q, Flow::StyleMix::Cursor);
	choose(u"Форма"_q, u"cursor_style"_q, FlowCursorNames(), 0);
	choose(u"Цвет курсора"_q, u"cursor_color"_q, {
		u"Акцент темы"_q, u"Цвет текста"_q, u"Радуга"_q, u"Голубой"_q,
		u"Лавандовый"_q, u"Малиновый"_q, u"Изумрудный"_q, u"Золотой"_q,
		u"Коралловый"_q, u"Белый"_q, u"Свой цвет"_q },
		prefs.value(u"cursor_custom_hex"_q).toString().trimmed().isEmpty() ? 0 : 10);
	const auto color = input(u"Свой цвет, например #69B9F7"_q, u"cursor_custom_hex"_q);
	check(u"Шлейф курсора"_q, u"cursor_trail"_q, true);
	check(u"Мигание курсора"_q, u"cursor_blink"_q, true);
	section(u"Подсказка в пустом поле сообщения"_q);
	const auto custom = !prefs.value(u"hint_custom_text"_q).toString().trimmed().isEmpty();
	check(u"Заменить подсказку"_q, u"hint_enabled"_q, custom);
	choose(u"Подсказка"_q, u"hint_preset"_q, Flow::HintPresets(), custom ? 0 : 1);
	input(u"Свой текст"_q, u"hint_custom_text"_q);
	box->addButton(tr::lng_settings_save(), [=] {
		const auto hex = FlowPresets::CursorColor(color->getLastText());
		if (!hex.isEmpty() && !QColor(hex).isValid()) {
			color->showError();
			return;
		}
		result->insert(u"cursor_custom_hex"_q, hex);
		const auto current = std::find_if(gPlugins.begin(), gPlugins.end(), [&](const auto &item) {
			return item.id == info.id && item.path == info.path && item.digest == info.digest;
		});
		if (current == gPlugins.end()) {
			box->showToast(u"Плагин изменился. Откройте настройки заново."_q);
			return;
		}
		if (!Files::SaveSettingsIfUnchanged(path, prefs, *result)) {
			const auto latest = Files::ReadSettingsChecked(path);
			if (!latest) {
				box->showToast(u"Не удалось прочитать файл настроек. Изменения не сохранены."_q);
			} else if (*latest != prefs) {
				box->showToast(u"Настройки Type Flow уже изменились. Ваши правки не сохранены. Откройте настройки заново."_q);
			} else {
				box->showToast(u"Не удалось сохранить настройки Type Flow. Проверьте доступ к файлу и свободное место."_q);
			}
			return;
		}
		if (current->loaded) Flow::by_utf8xbot_82402(current->flow, *result);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}
