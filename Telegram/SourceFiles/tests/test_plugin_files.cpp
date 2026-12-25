#include "plugins/components/plugin_files.h"
#include "tests/test_named_checks.hpp"

namespace {

using namespace Plugins::Files;

bool Write(const QString &path, const QByteArray &bytes) {
	auto file = QFile(path);
	return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString CheckDiscovery() {
	const auto directory = QTemporaryDir();
	const auto py = directory.filePath(QStringLiteral("a.PY"));
	const auto plugin = directory.filePath(QStringLiteral("b.plugin"));
	const auto other = directory.filePath(QStringLiteral("z.py.txt"));
	if (!directory.isValid() || !IsSourceFile(py) || !IsSourceFile(plugin)
		|| IsSourceFile(other) || !Write(py, "pass") || !Write(plugin, "pass")
		|| !Write(other, "pass") || !QDir().mkdir(directory.filePath(QStringLiteral("dir.py")))) {
		return QStringLiteral("Plugin file extensions or fixture setup");
	}
#ifdef Q_OS_UNIX
	if (!QFile::link(py, directory.filePath(QStringLiteral("link.py")))) {
		return QStringLiteral("Could not create the plugin link");
	}
#endif
	const auto entries = SourceEntries(directory.path());
	if (entries.size() != 2 || entries[0].absoluteFilePath() != plugin
		|| entries[1].absoluteFilePath() != py) {
		return QStringLiteral("Plugin discovery order or links");
	}
	return {};
}

QString CheckSource() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("demo.plugin"));
	const auto source = QByteArray("__id__ = 'demo'\n");
	if (!directory.isValid() || !Write(path, source) || ReadSource(path) != source) {
		return QStringLiteral("Cannot read a regular plugin");
	}
	auto output = QSaveFile(path);
	if (!WritePrivateFile(output, source) || !output.commit() || ReadSource(path) != source) {
		return QStringLiteral("Cannot install the private copy of a plugin");
	}
#ifdef Q_OS_UNIX
	if (QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::WriteGroup
		| QFileDevice::ReadOther | QFileDevice::WriteOther)) {
		return QStringLiteral("A plugin copy is accessible by other users");
	}
#endif
	const auto before = Digest(ReadSource(path));
	if (before.isEmpty() || !Write(path, "__id__ = 'demo'\npass\n")
		|| before == Digest(ReadSource(path))) {
		return QStringLiteral("A modified plugin retained its approval");
	}
	if (!Write(path, QByteArray("a\0b", 3)) || !ReadSource(path).isEmpty()
		|| !Write(path, {}) || !ReadSource(path).isEmpty()
		|| !QFile::resize(path, kMaxSourceBytes + 1)
		|| !ReadSource(path).isEmpty() || !Digest({}).isEmpty()) {
		return QStringLiteral("Invalid or oversized file accepted");
	}
	return {};
}

QString CheckSourceConfirmation() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("demo.py"));
	const auto id = QStringLiteral("demo");
	const auto flowId = QStringLiteral("type_flow_exteraflow");
	const auto digest = Digest("first");
	const auto qt = SourceApproval(digest, true);
	const auto python = SourceApproval(digest, false);
	if (!directory.isValid() || !SourceMatches(path, {}) || SourceMatches(path, digest)
		|| !Write(path, "first") || SourceMatches(path, {}) || !SourceMatches(path, digest)
		|| !Write(path, "second") || SourceMatches(path, digest) || SourceMatches(path, {})
		|| !Write(path, {}) || SourceMatches(path, {}) || SourceMatches(path, digest)) {
		return QStringLiteral("Unconfirmed file creation, replacement or deletion");
	}
	const auto empty = SourceFileRevision(path);
	if (empty.isEmpty() || !SourceMatches(path, empty) || !ReadSource(path).isEmpty()
		|| !Write(path, QByteArray("a\0b", 3)) || SourceMatches(path, empty)
		|| !SourceMatches(path, SourceFileRevision(path)) || !ReadSource(path).isEmpty()
		|| !QFile::resize(path, kMaxSourceBytes + 1) || !SourceFileRevision(path).isEmpty()) {
		return QStringLiteral("Damaged files must have distinct revision checks");
	}
#ifdef Q_OS_UNIX
	const auto link = directory.filePath(QStringLiteral("link.py"));
	if (!Write(path, "first") || !QFile::link(path, link) || SourceMatches(link, digest)
		|| !QFile::remove(path) || SourceMatches(link, {})) {
		return QStringLiteral("An existing or dangling link was accepted");
	}
#endif
	if (UsesQtAdapter({}, QStringLiteral("clicker"))
		|| UsesQtAdapter({}, QStringLiteral("card_reading"))
		|| !UsesQtAdapter({}, QStringLiteral("command_scanner"))
		|| !UsesQtAdapter({}, QStringLiteral("no_auto_play"))
		|| !UsesQtAdapter({}, QStringLiteral("download_eta"))
		|| !UsesQtAdapter({}, QStringLiteral("shareui_dkta_fixed"))
		|| !UsesQtAdapter({}, QStringLiteral("dancing_frog"))
		|| !UsesQtAdapter({}, QStringLiteral("local_contact_override"))
		|| !UsesQtAdapter({}, QStringLiteral("edit_mode"))
		|| !UsesQtAdapter({}, QStringLiteral("wpm_test"))
		|| qt == python || qt == digest || python == digest
		|| SourceApproved(qt, id, digest, false) || !SourceApproved(qt, id, digest, true)
		|| !SourceApproved(python, id, digest, false) || SourceApproved(python, id, digest, true)
		|| SourceApproved(qt, id, Digest("second"), true) || SourceApproved({}, id, {}, false)
		|| !SourceApproved(digest, id, digest, false) || !SourceApproved(digest, flowId, digest, true)
		|| SourceApproved(digest, flowId, digest, false)) {
		return QStringLiteral("Executable and Qt-only approvals or legacy migration");
	}
	return {};
}

QString CheckSettings() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("settings.json"));
	const auto settings = QJsonObject{ { QStringLiteral("saved"), true } };
	if (!directory.isValid() || !ValidId(QStringLiteral("demo-2._3"))
		|| ValidId(QStringLiteral("../demo")) || ValidId(QStringLiteral(".demo"))
		|| ValidId(QStringLiteral("demo\n")) || ValidId(QString(129, QLatin1Char('a')))
		|| !SaveSettings(path, settings) || ReadSettings(path) != settings) {
		return QStringLiteral("Invalid plugin id or settings round trip");
	}
	const auto huge = QJsonObject{ { QStringLiteral("text"),
		QString(kMaxSettingsBytes, QLatin1Char('a')) } };
	if (SaveSettings(path, huge) || ReadSettings(path) != settings
		|| !QFile::resize(path, kMaxSettingsBytes + 1) || !ReadSettings(path).isEmpty()
		|| !Write(path, "[1,2,3]") || !ReadSettings(path).isEmpty()) {
		return QStringLiteral("Oversized or malformed settings");
	}
#ifdef Q_OS_UNIX
	const auto dir = directory.filePath(QStringLiteral("real"));
	const auto link = directory.filePath(QStringLiteral("link"));
	const auto real = QDir(dir).filePath(QStringLiteral("test.json"));
	const auto alias = QDir(link).filePath(QStringLiteral("test.json"));
	if (!QDir().mkpath(dir) || !SaveSettings(real, settings) || !QFile::link(dir, link)
		|| !ReadSettings(alias).isEmpty() || SaveSettings(alias, {}) || ReadSettings(real) != settings) {
		return QStringLiteral("Settings directory link was followed");
	}
#endif
	return {};
}

QString CheckSettingValues() {
	const auto null = ParseSetting("null");
	if (!null || !null->isNull() || ParseSetting("") || ParseSetting("1,2")
		|| ParseSetting("NaN") || ParseSetting("-Infinity") || ParseSetting("[1,")
		|| ParseSetting("true") != QJsonValue(true)
		|| ParseSetting("[1,2]") != QJsonValue(QJsonArray{ 1, 2 })
		|| ParseSetting(R"("Привет")") != QJsonValue(QStringLiteral("Привет"))) {
		return QStringLiteral("A setting must be exactly one JSON value");
	}
	return {};
}

QString CheckStaleWrites() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("settings.json"));
	const auto first = QJsonObject{ { QStringLiteral("preset"), 1 } };
	const auto second = QJsonObject{ { QStringLiteral("preset"), 2 } };
	if (!directory.isValid() || ReadSettingsChecked(path) != QJsonObject()
		|| !SaveSettingsIfUnchanged(path, {}, first)
		|| SaveSettingsIfUnchanged(path, {}, second)
		|| !SaveSettingsIfUnchanged(path, first, second)
		|| SaveSettingsIfUnchanged(path, first, {}) || ReadSettings(path) != second) {
		return QStringLiteral("A stale settings page overwrote changes");
	}
	{
		auto lock = QLockFile(path + QStringLiteral(".lock"));
		if (!lock.tryLock(0) || SaveSettingsIfUnchanged(path, second, first)
			|| ReadSettingsChecked(path) != second) {
			return QStringLiteral("Concurrent settings writer was ignored");
		}
	}
	for (const auto data : { "", "[1]", "{bad" }) {
		if (!Write(path, data) || ReadSettingsChecked(path)
			|| SaveSettingsIfUnchanged(path, {}, first)) {
			return QStringLiteral("Invalid settings overwritten");
		}
	}
	if (!QFile::resize(path, kMaxSettingsBytes + 1) || ReadSettingsChecked(path)
		|| SaveSettingsIfUnchanged(path, {}, first)) {
		return QStringLiteral("Oversized settings overwritten");
	}
	return {};
}

QString CheckLibrary() {
	const auto directory = QTemporaryDir();
	const auto stage = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("demo.so"));
	const auto original = QByteArray(512 * 1024 + 27, 'a');
	const auto digest = Digest(original);
	if (!directory.isValid() || !stage.isValid() || !Write(path, original)
		|| LibraryDigest(path) != digest
		|| !StageLibrary(path, {}, stage).isEmpty()
		|| !StageLibrary(path, QStringLiteral("invalid"), stage).isEmpty()
		|| !StageLibrary(path, Digest("other"), stage).isEmpty()
		|| QFile::exists(stage.filePath(QStringLiteral("demo.so")))) {
		return QStringLiteral("Unapproved library or incorrect file digest");
	}
	const auto approved = StageLibrary(path, digest, stage);
	if (approved.isEmpty() || approved == path
		|| !StageLibrary(path, digest, stage).isEmpty() || !Write(path, "new")
		|| LibraryDigest(approved) != digest
		|| !StageLibrary(path, digest, QTemporaryDir()).isEmpty()) {
		return QStringLiteral("The library changed after confirmation");
	}
	return {};
}

QString CheckApprovals() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("state.json"));
	const auto first = QStringLiteral("demo");
	const auto second = QStringLiteral("other");
	const auto digest = Digest("abc");
	const auto approved = QJsonObject{ { first, digest } };
	if (!directory.isValid() || !ReadApprovals(path).isEmpty()
		|| !SetApproval(path, first, {}) || QFile::exists(path)
		|| !Write(path, R"({"version":1,"disabled":[]})")
		|| !ReadApprovals(path).isEmpty()
		|| !SetApproval(path, first, digest) || ReadApprovals(path) != approved
		|| !SetApproval(path, second, digest) || ReadApprovals(path).size() != 2
		|| !SetApproval(path, first, {}) || ReadApprovals(path).contains(first)
		|| !SetApproval(path, second, Digest("new")) || ReadApprovals(path).size() != 1
		|| !SetApproval(path, second, {}) || !ReadApprovals(path).isEmpty()
		|| SetApproval(directory.path(), first, digest)) {
		return QStringLiteral("Approval, revocation or legacy migration");
	}
	for (const auto data : { R"({"version":2,"approved":)",
		R"({"version":2,"approved":[]})", R"({"version":3,"approved":{}})" }) {
		if (!Write(path, data) || !ReadApprovals(path).isEmpty()
			|| SetApproval(path, first, digest) || ReadSource(path) != data) {
			return QStringLiteral("Malformed or unknown approval file overwritten");
		}
	}
	if (!QFile::remove(path) || !SetApproval(path, first, digest)) {
		return QStringLiteral("Creating private approval file");
	}
	auto lock = QLockFile(path + QStringLiteral(".lock"));
	if (!lock.tryLock(0) || SetApproval(path, second, digest) || ReadApprovals(path) != approved) {
		return QStringLiteral("Another writer's approval lock was ignored");
	}
#ifdef Q_OS_UNIX
	const auto link = directory.filePath(QStringLiteral("link"));
	if ((QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther))
		|| !QFile::link(path, link)
		|| !ReadSource(link).isEmpty()
		|| !LibraryDigest(link).isEmpty()
		|| SetApproval(link, second, digest)
		|| ReadApprovals(path) != approved) {
		return QStringLiteral("Private file permissions or link handling");
	}
#endif
	return {};
}

}

int main() {
	return Test::NamedChecks::Run({
		{ "plugin discovery", CheckDiscovery },
		{ "plugin source", CheckSource },
		{ "plugin confirmation and updates", CheckSourceConfirmation },
		{ "plugin settings", CheckSettings },
		{ "JSON setting values", CheckSettingValues },
		{ "settings update conflicts", CheckStaleWrites },
		{ "native library confirmation", CheckLibrary },
		{ "stored plugin approvals", CheckApprovals },
	});
}
