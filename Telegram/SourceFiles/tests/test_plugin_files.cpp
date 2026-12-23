#include "plugins/components/plugin_files.h"
#include "tests/test_named_checks.hpp"

namespace {

using namespace Plugins::Files;

bool Write(const QString &path, const QByteArray &bytes) {
	auto file = QFile(path);
	return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString CheckSource() {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QStringLiteral("demo.plugin"));
	const auto source = QByteArray("__id__ = 'demo'\n");
	if (!directory.isValid() || !Write(path, source) || ReadSource(path) != source) {
		return QStringLiteral("Cannot read a regular plugin");
	}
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
	const auto approved = QJsonObject{ { QStringLiteral("demo"), Digest("abc") } };
	if (!directory.isValid() || !ReadApprovals(path).isEmpty()
		|| !Write(path, R"({"version":1,"disabled":[]})")
		|| !ReadApprovals(path).isEmpty()
		|| !Write(path, R"({"version":2,"approved":)")
		|| !ReadApprovals(path).isEmpty()
		|| !SaveApprovals(path, approved) || ReadApprovals(path) != approved
		|| !SaveApprovals(path, {}) || !ReadApprovals(path).isEmpty()
		|| SaveApprovals(directory.path(), approved)) {
		return QStringLiteral("Approval, revocation or malformed state");
	}
#ifdef Q_OS_UNIX
	const auto link = directory.filePath(QStringLiteral("link"));
	if ((QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther))
		|| !QFile::link(path, link)
		|| !ReadSource(link).isEmpty()
		|| !LibraryDigest(link).isEmpty()
		|| SaveApprovals(link, approved)
		|| !ReadApprovals(path).isEmpty()) {
		return QStringLiteral("Private file permissions or link handling");
	}
#endif
	return {};
}

}

int main() {
	return Test::NamedChecks::Run({
		{ "plugin source", CheckSource },
		{ "native library confirmation", CheckLibrary },
		{ "stored plugin approvals", CheckApprovals },
	});
}
