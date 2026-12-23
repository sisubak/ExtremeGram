#pragma once

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>

namespace Plugins::Files {

inline constexpr auto kMaxSourceBytes = 64 * 1024 * 1024;

[[nodiscard]] inline QByteArray ReadSource(const QString &path) {
	const auto info = QFileInfo(path);
	if (!info.isFile() || info.isSymLink()
		|| info.size() <= 0 || info.size() > kMaxSourceBytes) {
		return {};
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto bytes = file.read(info.size() + 1);
	return (file.error() == QFileDevice::NoError
		&& file.atEnd()
		&& bytes.size() == info.size()
		&& !bytes.contains('\0')) ? bytes : QByteArray();
}

[[nodiscard]] inline QString Digest(const QByteArray &bytes) {
	return bytes.isEmpty() ? QString() : QString::fromLatin1(
		QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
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
		hash.addData(QByteArrayView(buffer.constData(), qsizetype(count)));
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

[[nodiscard]] inline QJsonObject ReadApprovals(const QString &path) {
	const auto info = QFileInfo(path);
	auto file = QFile(path);
	if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto data = file.read(1024 * 1024);
	if (!file.atEnd() || file.error() != QFileDevice::NoError) {
		return {};
	}
	const auto object = QJsonDocument::fromJson(data).object();
	return (object.value(QStringLiteral("version")).toInt() == 2)
		? object.value(QStringLiteral("approved")).toObject()
		: QJsonObject();
}

[[nodiscard]] inline bool SaveApprovals(
		const QString &path,
		const QJsonObject &approved) {
	const auto data = QJsonDocument(QJsonObject{
		{ QStringLiteral("version"), 2 },
		{ QStringLiteral("approved"), approved },
	}).toJson(QJsonDocument::Compact);
	auto file = QSaveFile(path);
	if (data.size() > 1024 * 1024 || QFileInfo(path).isSymLink()
		|| !file.open(QIODevice::WriteOnly)) {
		return false;
	}
#ifdef Q_OS_UNIX
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
		return false;
	}
#endif
	return file.write(data) == data.size() && file.commit();
}

}
