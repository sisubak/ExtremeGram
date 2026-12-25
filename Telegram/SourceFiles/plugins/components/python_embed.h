/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <Python.h>
#include <QtCore/QString>

namespace Plugins::PythonEmbed {

[[nodiscard]] QString FromPyObject(PyObject *object);
[[nodiscard]] PyObject *ToPyString(const QString &value);
[[nodiscard]] QString TakePythonError(bool showModule = true);

// Event source filters. GUI code reads these without acquiring the GIL.
struct HookInterest {
	bool incoming = false;
	bool outgoing = false;
	bool beforeSend = false;
	bool chatOpened = false;
};
[[nodiscard]] HookInterest CurrentHookInterest();
PyObject *HostHooksChanged(PyObject *, PyObject *args);
PyObject *HostShimSource(PyObject *, PyObject *args);
PyObject *HostShimNames(PyObject *, PyObject *);
[[nodiscard]] bool RegisterHostModule(PyMethodDef *methods);
[[nodiscard]] bool RunBootstrap();
[[nodiscard]] bool ExecutePlugin(PyObject *module, const QByteArray &source);

} // namespace Plugins::PythonEmbed
