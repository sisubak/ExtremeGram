#include "plugins/components/command_hints.h"

#include <cassert>

namespace {

using Plugins::CommandHints::FromSource;
using Plugins::CommandHints::RolePlay;

void TestLiterals() {
	const auto names = FromSource(R"PY(
COMMANDS = ('.PetPet', '.ПетПет', '.petpet')
COMMAND_TRIGGER = ".гадать"
CHESS_COMMAND = ".chess"  # command for starting a game
HELP_COMMAND = '.chesshelp'
if command == '.rpadd': pass
if message.startswith(".demo_2"): pass
if command == ".RPADD": pass
)PY");
	assert(names == QStringLiteral(
		".chess .chesshelp .demo_2 .petpet .rpadd .гадать .петпет").split(QChar(u' ')));
}

void TestCommandPrefixes() {
	const auto names = FromSource(R"PY(
if lower_strip.startswith(".m ") and len(text_strip) > 3: pass
if lower_strip.startswith( '.madd ' ): pass
if lower_strip.startswith(
        ".mmeme "): pass
if lower_strip.startswith(".тест "): pass
if lower_strip.startswith(".many  "): pass
if lower_strip.startswith(".example text"): pass
if lower_strip.endswith(".suffix "): pass
if startswith(".unbound "): pass
if lower_strip == ".equal ": pass
help_text = 'try msg.startswith(".demo ")'
)PY");
	assert(names == QStringLiteral(".m .madd .mmeme .тест").split(QChar(u' ')));
}

void TestIgnoredText() {
	const auto names = FromSource(R"PY(
# command = ".commented"
description = '''Use ".other" or '.hidden' in another plugin.'''
html = """<div class='.style'>
  '.example'
</div>"""
help_text = "Escape \" this '.quoted' name and # keep going"
help_text = 'try ".demo"'
files = ('.py', '.plugin', '.part', '.PNG', '.wav', '.gif', '.webp', '.jpg', '.jpeg')
invalid = ('.', '.x ', ' .x', '.a.b', '.x/y', '.name-here', '.x\n', '.name @person')
if command == '.ok': pass # '.ignored'
)PY");
	assert(names == QStringList{ QStringLiteral(".ok") });
	assert(FromSource({}).isEmpty());
	assert(FromSource("'.unterminated").isEmpty());
	assert(FromSource("''' '.unclosed'\n").isEmpty());
	assert(FromSource("'.invalid\xff'").isEmpty());
}

QJsonObject Settings(const QString &data) {
	return { { QStringLiteral("rp_commands"), data } };
}

void TestRolePlay() {
	const auto settings = Settings(QStringLiteral(R"JSON({
		"обнять": "{user} обнимает {target}", "ОБНЯТЬ": ".private",
		"hi_2": "hi", "": "invalid", "two words": "invalid",
		"incomplete": null, "nested": {"secret": "ignored"}
	})JSON"));
	assert(RolePlay(settings) == QStringLiteral(".hi_2 .обнять").split(QChar(u' ')));
	assert(RolePlay({}).isEmpty());
	assert(RolePlay(Settings(QStringLiteral("[1, 2]"))).isEmpty());
	assert(RolePlay(Settings(QStringLiteral("{bad json"))).isEmpty());
}

void TestLimits() {
	const auto limit = QByteArray(48, 'a');
	assert(FromSource("'." + limit + "'").size() == 1);
	assert(FromSource("'." + limit + "x'").isEmpty());
	assert(FromSource("'.demo'" + QByteArray(4 * 1024 * 1024, ' ')).isEmpty());
	assert(RolePlay(Settings(QString(1024 * 1024, QChar(u' '))
		+ QStringLiteral("{\"hi\":\"text\"}"))).isEmpty());
	auto source = QByteArray();
	auto entries = QJsonObject();
	for (auto i = 0; i != 180; ++i) {
		const auto key = QStringLiteral("cmd%1").arg(i);
		source += "'." + key.toUtf8() + "',\n";
		entries.insert(key, QStringLiteral("reply"));
	}
	const auto json = QJsonDocument(entries).toJson(QJsonDocument::Compact);
	assert(FromSource(source).size() == 128);
	assert(RolePlay(Settings(QString::fromUtf8(json))).size() == 128);
}

} // namespace

int main() {
	TestLiterals();
	TestCommandPrefixes();
	TestIgnoredText();
	TestRolePlay();
	TestLimits();
}
