#pragma once

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLockFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>

#include <optional>

namespace Plugins::Files {

inline constexpr auto kMaxSourceBytes = 64 * 1024 * 1024;

[[nodiscard]] inline bool IsSourceFile(const QString &name) {
	return name.endsWith(QStringLiteral(".plugin"), Qt::CaseInsensitive)
		|| name.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive);
}

[[nodiscard]] inline QFileInfoList SourceEntries(const QString &directory) {
	const auto dir = QDir(directory);
	const auto filters = QDir::Files | QDir::Readable | QDir::NoSymLinks;
	// Existing .plugin installs retain precedence if a .py has the same ID.
	auto result = dir.entryInfoList({ QStringLiteral("*.plugin") }, filters, QDir::Name);
	result.append(dir.entryInfoList({ QStringLiteral("*.py") }, filters, QDir::Name));
	return result;
}

[[nodiscard]] inline bool ValidId(const QString &id) {
	static const auto pattern = QRegularExpression(
		QStringLiteral("\\A[A-Za-z0-9_-][A-Za-z0-9._-]{0,127}\\z"));
	return pattern.match(id).hasMatch() && !id.endsWith(QLatin1Char('.'));
}

// Invalid or empty sources can still be removed or replaced after explicit
// confirmation. Only ReadSource() returns bytes for inspection and loading.
[[nodiscard]] inline std::optional<QByteArray> ReadFileBytes(
		const QString &path,
		qint64 limit) {
	const auto info = QFileInfo(path);
	if (!info.isFile() || info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()
		|| info.size() < 0 || info.size() > limit) {
		return std::nullopt;
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
	const auto bytes = file.read(info.size() + 1);
	if (file.error() != QFileDevice::NoError || !file.atEnd() || bytes.size() != info.size()) {
		return std::nullopt;
	}
	return bytes;
}

[[nodiscard]] inline QByteArray ReadSource(const QString &path) {
	const auto bytes = ReadFileBytes(path, kMaxSourceBytes);
	return (bytes && !bytes->contains('\0')) ? *bytes : QByteArray();
}

[[nodiscard]] inline QString FileRevision(const QByteArray &bytes) {
	return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

[[nodiscard]] inline QString SourceFileRevision(const QString &path) {
	const auto bytes = ReadFileBytes(path, kMaxSourceBytes);
	return bytes ? FileRevision(*bytes) : QString();
}

[[nodiscard]] inline QString Digest(const QByteArray &bytes) {
	return bytes.isEmpty() ? QString() : FileRevision(bytes);
}

// An empty revision means the destination was absent, never an unreadable file.
[[nodiscard]] inline bool SourceMatches(const QString &path, const QString &revision) {
	const auto info = QFileInfo(path);
	if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()) {
		return false;
	}
	return revision.isEmpty() ? !info.exists() : SourceFileRevision(path) == revision;
}

[[nodiscard]] inline bool UsesQtAdapter(const QJsonObject &flow, const QString &adapter) {
	return !flow.isEmpty() || adapter == QStringLiteral("cubes")
		|| adapter == QStringLiteral("pet") || adapter == QStringLiteral("command_scanner")
		|| adapter == QStringLiteral("no_auto_play") || adapter == QStringLiteral("download_eta")
		|| adapter == QStringLiteral("dancing_frog") || adapter == QStringLiteral("wpm_test")
		|| adapter == QStringLiteral("local_contact_override")
		|| adapter == QStringLiteral("edit_mode")
		|| adapter == QStringLiteral("shareui_dkta_fixed");
}

[[nodiscard]] inline QString SourceApproval(const QString &digest, bool qtOnly) {
	if (digest.isEmpty()) return {};
	return (qtOnly ? QStringLiteral("qt:") : QStringLiteral("python:")) + digest;
}

[[nodiscard]] inline bool SourceApproved(
		const QString &approval,
		const QString &id,
		const QString &digest,
		bool qtOnly) {
	if (digest.isEmpty()) return false;
	if (approval == SourceApproval(digest, qtOnly)) return true;
	// Before approval scopes, Type Flow was the only source whose enable
	// button could save a bare digest without an executable-code prompt.
	return approval == digest && (qtOnly || id != QStringLiteral("type_flow_exteraflow"));
}

[[nodiscard]] inline QString LibraryDigest(
		const QString &path,
		QFile *copy = nullptr) {
	const auto info = QFileInfo(path);
	auto file = QFile(path);
	if (!info.isFile() || info.isSymLink() || info.size() <= 0
		|| !file.open(QIODevice::ReadOnly)) {
		return {};
	}
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	auto buffer = QByteArray(128 * 1024, Qt::Uninitialized);
	auto left = info.size();
	while (left > 0) {
		const auto count = file.read(buffer.data(), qMin<qint64>(left, buffer.size()));
		if (count <= 0 || (copy && copy->write(buffer.constData(), count) != count)) {
			return {};
		}
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		hash.addData(QByteArrayView(buffer.constData(), qsizetype(count)));
#else
		hash.addData(buffer.constData(), int(count));
#endif
		left -= count;
	}
	return (file.atEnd() && file.error() == QFileDevice::NoError)
		? QString::fromLatin1(hash.result().toHex())
		: QString();
}

[[nodiscard]] inline QString StageLibrary(
		const QString &path,
		const QString &approved,
		const QTemporaryDir &directory) {
	if (approved.size() != 64 || !directory.isValid()) {
		return {};
	}
	auto copy = QFile(directory.filePath(QFileInfo(path).fileName()));
	if (!copy.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
		return {};
	}
	if (LibraryDigest(path, &copy) != approved || !copy.flush()) {
		copy.remove();
		return {};
	}
	return copy.fileName();
}

inline constexpr auto kMaxSettingsBytes = 1024 * 1024;

// Missing settings start with an empty object. Never treat a failed read
// as permission to replace an existing file with default settings.
[[nodiscard]] inline std::optional<QJsonObject> ReadSettingsChecked(const QString &path) {
	const auto info = QFileInfo(path);
	if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()) {
		return std::nullopt;
	}
	if (!info.exists()) {
		return QJsonObject();
	}
	const auto data = ReadFileBytes(path, kMaxSettingsBytes);
	if (!data) return std::nullopt;
	const auto document = QJsonDocument::fromJson(*data);
	if (!document.isObject()) {
		return std::nullopt;
	}
	return document.object();
}

// A JSON document in Qt requires an object or an array. Wrapping a single
// value also lets us distinguish valid JSON null from invalid input.
[[nodiscard]] inline std::optional<QJsonValue> ParseSetting(const QByteArray &json) {
	const auto document = QJsonDocument::fromJson("[" + json + "]");
	const auto values = document.array();
	if (values.size() != 1) return std::nullopt;
	return values.at(0);
}

[[nodiscard]] inline QJsonObject ReadSettings(const QString &path) {
	return ReadSettingsChecked(path).value_or(QJsonObject());
}

// The caller commits only after rechecking the destination. Source files
// may contain local configuration just like the JSON settings files.
[[nodiscard]] inline bool WritePrivateFile(QSaveFile &file, const QByteArray &data) {
	const auto info = QFileInfo(file.fileName());
	if (info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink()
		|| !file.open(QIODevice::WriteOnly)) {
		return false;
	}
#ifdef Q_OS_UNIX
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
		return false;
	}
#endif
	return file.write(data) == data.size();
}

[[nodiscard]] inline bool SaveSettings(
		const QString &path,
		const QJsonObject &settings) {
	const auto data = QJsonDocument(settings).toJson(QJsonDocument::Compact);
	auto file = QSaveFile(path);
	return data.size() <= kMaxSettingsBytes && WritePrivateFile(file, data) && file.commit();
}

[[nodiscard]] inline bool SaveSettingsIfUnchanged(
		const QString &path,
		const QJsonObject &original,
		const QJsonObject &settings) {
	if (QFileInfo(QFileInfo(path).absolutePath()).isSymLink()) return false;
	auto lock = QLockFile(path + QStringLiteral(".lock"));
	return lock.tryLock(0)
		&& ReadSettingsChecked(path) == original
		&& SaveSettings(path, settings);
}

[[nodiscard]] inline QJsonObject ReadApprovals(const QString &path) {
	const auto object = ReadSettings(path);
	return (object.value(QStringLiteral("version")).toInt() == 2)
		? object.value(QStringLiteral("approved")).toObject()
		: QJsonObject();
}

// Only change the selected plugin. An old manager window must never
// restore other approvals that have since been revoked on disk.
[[nodiscard]] inline bool SetApproval(
		const QString &path,
		const QString &key,
		const QString &approval) {
	if (key.isEmpty() || QFileInfo(QFileInfo(path).absolutePath()).isSymLink()) return false;
	auto lock = QLockFile(path + QStringLiteral(".lock"));
	if (!lock.tryLock(0)) return false;
	auto state = ReadSettingsChecked(path);
	if (!state) return false;
	const auto version = state->value(QStringLiteral("version")).toInt();
	const auto entries = state->value(QStringLiteral("approved"));
	if (version == 2) {
		if (!entries.isObject()) return false;
	} else if (!state->isEmpty() && version != 1) {
		return false;
	}
	auto approved = (version == 2) ? entries.toObject() : QJsonObject();
	if (approval.isEmpty()) {
		if (!approved.contains(key)) return true;
		approved.remove(key);
	} else {
		if (approved.value(key) == approval) return true;
		approved.insert(key, approval);
	}
	if (version != 2) *state = QJsonObject{ { QStringLiteral("version"), 2 } };
	state->insert(QStringLiteral("approved"), approved);
	return SaveSettings(path, *state);
}

}
