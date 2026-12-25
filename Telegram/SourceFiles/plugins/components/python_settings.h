#pragma once

// Included by library.h in the private Plugins namespace.
void DesktopSettingsBox(
		Panel box,
		QString id,
		QString title,
		QJsonObject data,
		int depth);

struct DesktopSettingsState {
	rpl::lifetime rows;
	QPointer<Ui::GenericBox> editor;
	Fn<void()> refresh;
	bool pending = false;
	bool closed = false;
};

void DesktopSettingsRows(
		Panel box,
		const QString &id,
		const QJsonObject &data,
		int depth,
		DesktopSettingsState *state) {
	auto &lifetime = state->rows;
	const auto opened = [=](Panel editor) {
		state->editor = editor.get();
		editor->boxClosing() | rpl::on_next(crl::guard(box, [=] {
			state->editor.clear();
			if (state->pending && !state->closed) {
				crl::on_main(box, [=] {
					if (state->pending) state->refresh();
				});
			}
		}), editor->lifetime());
	};
	const auto list = box->verticalLayout();
	const auto page = data.value(u"page"_q).toString();
	for (const auto &entry : data.value(u"rows"_q).toArray()) {
		const auto row = entry.toObject();
		const auto kind = row.value(u"type"_q).toString();
		const auto text = row.value(u"text"_q).toString();
		const auto emphasis = row.value(u"style"_q).toString();
		const auto &buttonStyle = (emphasis == u"red"_q)
			? st::settingsAttentionButton
			: (emphasis == u"accent"_q)
			? st::settingsButtonLightNoIcon
			: st::settingsButtonNoIcon;
		const auto value = row.value(u"value"_q);
		const auto token = row.value(u"token"_q).toString();
		const auto change = [=](QJsonValue next) {
			const auto result = PythonSettings(id, {
				{ u"action"_q, u"change"_q }, { u"page"_q, page },
				{ u"token"_q, token }, { u"value"_q, next },
			});
			if (result.value(u"conflict"_q).toBool()) {
				state->pending = true;
				if (kind == u"input"_q || kind == u"edit_text"_q) {
					return u"Настройка изменилась. Скопируйте правку и откройте поле заново."_q;
				}
				box->showToast(u"Настройка уже изменилась. Проверьте новое значение."_q);
			} else if (result.value(u"callbackFailed"_q).toBool()) {
				box->showToast(u"Настройка сохранена, но обработчик плагина завершился с ошибкой."_q);
			}
			return result.value(u"error"_q).toString();
		};
		const auto apply = [=](QJsonValue next) {
			const auto error = change(next);
			if (!error.isEmpty()) {
				box->showToast(error);
				crl::on_main(box, [=] { box->closeBox(); });
			}
		};
		if (kind == u"header"_q) {
			Ui::AddSubsectionTitle(list, rpl::single(text));
		} else if (kind == u"divider"_q) {
			Ui::AddDivider(list);
			by_utf8xbot_83605(list, text);
		} else if (kind == u"switch"_q) {
			const auto state = lifetime.make_state<rpl::variable<bool>>(value.toBool());
			by_utf8xbot_83608(box, text, state);
			state->changes() | rpl::on_next([=](bool on) { apply(on); }, lifetime);
		} else if (kind == u"selector"_q) {
			auto items = QStringList();
			for (const auto &item : row.value(u"items"_q).toArray()) {
				items.push_back(item.toString());
			}
			if (items.isEmpty()) continue;
			const auto state = lifetime.make_state<rpl::variable<int>>(value.toInt());
			by_utf8xbot_83607(box, text, std::move(items), state, opened);
			state->changes() | rpl::on_next([=](int index) { apply(index); }, lifetime);
		} else if (kind == u"input"_q || kind == u"edit_text"_q) {
			const auto current = std::make_shared<QString>(value.toString());
			const auto limit = std::clamp(row.value(u"limit"_q).toInt(4096), 1, 4096);
			const auto multi = row.value(u"multiline"_q).toBool();
			by_utf8xbot_83604(list, text, nullptr, [=] {
				box->getDelegate()->show(Box([=](Panel editor) {
					by_utf8xbot_83603(editor, text);
					opened(editor);
					using Mode = Ui::InputField::Mode;
					const auto field = editor->addRow(object_ptr<Ui::InputField>(editor,
						st::defaultInputField, multi ? Mode::MultiLine : Mode::SingleLine,
						rpl::single(text), *current));
					// The Qt document counts UTF-16 units or embedded emoji, while
					// the Python setting counts Unicode code points.
					field->setMaxLength(limit * 2);
					if (multi) field->setMaxHeight(style::ConvertScale(250));
					editor->setFocusCallback([=] { field->setFocus(); });
					editor->addButton(tr::lng_settings_save(), crl::guard(box, [=] {
						const auto next = field->getLastText();
						if (next != *current) {
							if (next.toUcs4().size() > limit) {
								field->showError();
								editor->showToast(u"Максимум символов — %1."_q.arg(limit));
								return;
							}
							const auto error = change(next);
							if (!error.isEmpty()) {
								field->showError();
								editor->showToast(error);
								return;
							}
							*current = next;
						}
						editor->closeBox();
					}));
					editor->addButton(tr::lng_cancel(), [=] { editor->closeBox(); });
				}));
			});
		} else if (row.value(u"clickable"_q).toBool()) {
			const auto button = Settings::AddButtonWithIcon(list, rpl::single(text), buttonStyle);
			button->setAllowTextLines(2);
			button->setClickedCallback([=] {
				if (depth >= 12) {
					box->showToast(u"Слишком много вложенных страниц."_q);
					return;
				}
				const auto next = PythonSettings(id, {
					{ u"action"_q, u"click"_q }, { u"page"_q, page }, { u"token"_q, token },
				});
				if (next.contains(u"error"_q)) {
					box->showToast(next.value(u"error"_q).toString());
				} else if (next.contains(u"page"_q)) {
					box->getDelegate()->show(Box(DesktopSettingsBox, id, text, next, depth + 1));
				}
			});
		} else if (!emphasis.isEmpty() && !text.isEmpty()) {
			const auto labelStyle = lifetime.make_state<style::FlatLabel>(st::boxDividerLabel);
			labelStyle->textFg = buttonStyle.textFg;
			const auto label = list->add(object_ptr<Ui::FlatLabel>(
				list, text, *labelStyle), st::boxRowPadding);
			label->setBreakEverywhere(true);
			label->setSelectable(true);
		} else {
			by_utf8xbot_83605(list, text);
		}
		by_utf8xbot_83605(list, row.value(u"subtext"_q).toString());
	}
}

void DesktopSettingsBox(
		Panel box,
		QString id,
		QString title,
		QJsonObject data,
		int depth) {
	by_utf8xbot_83603(box, title);
	const auto page = data.value(u"page"_q).toString();
	box->lifetime().add([=] {
		(void)PythonSettings(id, { { u"action"_q, u"close"_q }, { u"page"_q, page } });
	});
	const auto state = box->lifetime().make_state<DesktopSettingsState>();
	state->refresh = [=] {
		if (state->closed) return;
		// Keep the token and initial value of a field valid until its editor closes.
		if (state->editor) {
			state->pending = true;
			return;
		}
		state->pending = false;
		const auto fresh = PythonSettings(id, {
			{ u"action"_q, u"refresh"_q }, { u"page"_q, page },
		});
		if (fresh.contains(u"error"_q)) {
			box->showToast(fresh.value(u"error"_q).toString());
			return;
		}
		box->verticalLayout()->clear();
		state->rows.destroy();
		DesktopSettingsRows(box, id, fresh, depth, state);
	};
	DesktopSettingsRows(box, id, data, depth, state);
	box->boxClosing() | rpl::on_next([=] { state->closed = true; }, box->lifetime());
	PythonSettingsChanges(id) | rpl::on_next([=](bool active) {
		if (active) {
			state->refresh();
		} else if (!state->closed) {
			state->closed = true;
			crl::on_main(box, [=] {
				if (state->editor) state->editor->closeBox();
				box->closeBox();
			});
		}
	}, box->lifetime());
	box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
}
