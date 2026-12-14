#include "ShortcutConfig.h"

#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>

#include <cstdio>

namespace {

bool Check(bool condition, const char *description) {
	if (!condition) {
		std::fprintf(stderr, "FAILED: %s\n", description);
	}
	return condition;
}

QKeySequence Sequence(const char *text) {
	return QKeySequence::fromString(QString::fromLatin1(text), QKeySequence::PortableText);
}

bool Write(const QString &path, const QByteArray &contents) {
	QFile file(path);
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
		   file.write(contents) == contents.size();
}

}

int main(int argc, char **argv) {
	QGuiApplication app(argc, argv);
	QTemporaryDir directory;
	if (!Check(directory.isValid(), "create temporary directory")) {
		return 1;
	}
	const QString path = directory.filePath(QStringLiteral("shortcuts.yaml"));
	const QString main = QStringLiteral("main_window");
	const QString text = QStringLiteral("text_area");
	const QString dialog = QStringLiteral("dialog");
	const QString normal = QStringLiteral("normal");
	const QString inverse = QStringLiteral("inverse");
	const QString find = QStringLiteral("find");
	const QString move = QStringLiteral("move");
	const QString close = QStringLiteral("close");
	const QString mark = QStringLiteral("mark");
	const QString fixed = QStringLiteral("fixed");
	const QVector<ShortcutConfig::Definition> definitions = {
		{main, find, normal, {Sequence("Ctrl+F")}, 1, 1},
		{main, find, inverse, {Sequence("Ctrl+Shift+F")}, 1, 1},
		{text, move, normal, {Sequence("Right"), Sequence("Ctrl+Right")}, 1, 1},
		{dialog, close, normal, {Sequence("Ctrl+F")}, 2, 1},
		{main, mark, normal, {Sequence("Alt+M, A")}, 1, 2},
		{main, QStringLiteral("chord"), normal, {}, 1, 4},
		{main, QStringLiteral("existing_overlap"), normal, {Sequence("Right")}, 1, 1},
		{main, fixed, normal, {Sequence("F10")}, 1, 1, ShortcutConfig::Source::Fixed},
	};
	ShortcutConfig config(definitions);
	QString error;
	bool ok = true;
	ok &= Check(config.load(path, &error), "missing file retains defaults");
	ok &= Check(config.bindings(main, find) == QList<QKeySequence>{Sequence("Ctrl+F")}, "default binding");
	ok &= Check(Write(path, "main_window:\n  find:\n    normal: [Alt+F, F3]\ntext_area:\n  move: []\n"), "write valid file");
	ok &= Check(config.load(path, &error), "load valid partial overrides");
	ok &= Check(config.bindings(main, find) == (QList<QKeySequence>{Sequence("Alt+F"), Sequence("F3")}), "alternative bindings");
	ok &= Check(config.bindings(main, find, inverse) == QList<QKeySequence>{Sequence("Ctrl+Shift+F")}, "inverse remains independent");
	ok &= Check(config.bindings(text, move).isEmpty(), "empty list disables a command");
	ok &= Check(config.bindings(dialog, close) == QList<QKeySequence>{Sequence("Ctrl+F")}, "separate context retains defaults");

	const auto reject = [&](const QByteArray &yaml, const char *description) {
		if (!Write(path, yaml)) {
			return Check(false, "write invalid file");
		}
		if (!Check(!config.load(path, &error) && !error.isEmpty(), description)) {
			return false;
		}
		return Check(config.bindings(main, find) == (QList<QKeySequence>{Sequence("Alt+F"), Sequence("F3")}),
					 "failed load is atomic");
	};
	ok &= reject("unknown: {}\n", "reject unknown context");
	ok &= reject("main_window:\n  typo: [F4]\n", "reject unknown command");
	ok &= reject("main_window:\n  find:\n    backwards: [F4]\n", "reject unknown variant");
	ok &= reject("main_window:\n  find: Ctrl+F\n", "reject non-list");
	ok &= reject("main_window:\n  find: [NotARealKey]\n", "reject invalid key");
	ok &= reject("text_area:\n  move: ['Ctrl+K, Ctrl+C']\n", "reject unsupported editor chord");
	ok &= reject("main_window:\n  chord: ['Ctrl+K, Ctrl+C, Ctrl+Q, Ctrl+W, Ctrl+E']\n", "reject overlong chord");
	ok &= reject("main_window:\n  chord: [F4, 'F4, F5']\n", "reject overlapping alternatives");
	ok &= reject("main_window:\n  find: [F4, F4]\n", "reject duplicate alternatives");
	ok &= reject("main_window:\n  find: [F4]\n  find: [F5]\n", "reject duplicate command");
	ok &= reject("main_window:\n  find:\n    normal: [F4]\n    normal: [F5]\n", "reject duplicate variant");
	ok &= reject("main_window:\n  find: [Right]\n", "reject conflict with default");
	ok &= reject("main_window:\n  find: [Alt+M]\n", "reject overlapping chord prefix");
	ok &= reject("main_window:\n  find: [F4]\n  fixed: [F5]\n", "reject fixed shortcut override");
	ok &= Check(error.contains(QStringLiteral("fixed and cannot be configured")), "report fixed shortcut");
	ok &= reject("main_window:\n  fixed: []\n", "reject unbinding fixed shortcut");
	ok &= reject("main_window:\n  find: [F10]\n", "reject conflict with fixed shortcut");
	ok &= reject("main_window: [\n", "reject malformed YAML");
	ok &= reject("main_window:\n  find: [F4]\n---\nmain_window:\n  find: [F5]\n", "reject multiple YAML documents");
	ok &= Check(Write(path, "main_window:\n  find: ['Ctrl+,']\n"), "write comma shortcut");
	ok &= Check(config.load(path, &error), "accept comma key");
	ok &= Check(config.bindings(main, find) == QList<QKeySequence>{Sequence("Ctrl+,")}, "preserve comma key");
	ok &= Check(Write(path, "main_window:\n  mark: ['Ctrl+,, Ctrl+Q']\n"), "write chord with comma key");
	ok &= Check(config.load(path, &error), "accept comma key in chord");
	ok &= Check(config.bindings(main, mark) == QList<QKeySequence>{Sequence("Ctrl+,, Ctrl+Q")}, "preserve comma chord");
	ok &= Check(Write(path, "main_window:\n  mark: ['Ctrl++, Ctrl+Q']\n"), "write chord with plus key");
	ok &= Check(config.load(path, &error), "accept plus key in chord");
	ok &= Check(config.bindings(main, mark) == QList<QKeySequence>{Sequence("Ctrl++, Ctrl+Q")}, "preserve plus chord");
	ok &= Check(Write(path, "dialog:\n  close: [Ctrl+F]\n"), "write independent dialog shortcut");
	ok &= Check(config.load(path, &error), "accept identical keys in disjoint contexts");
	ok &= Check(Write(path, "main_window:\n  find:\n    inverse: []\n"), "write inverse override");
	ok &= Check(config.load(path, &error), "load inverse override");
	ok &= Check(config.bindings(main, find) == QList<QKeySequence>{Sequence("Ctrl+F")}, "omitted normal resets to default");
	ok &= Check(config.bindings(main, find, inverse).isEmpty(), "disable inverse independently");
	ok &= Check(Write(path, ""), "write empty file");
	ok &= Check(config.load(path, &error), "empty file retains defaults");
	ok &= Check(config.bindings(main, find, inverse) == QList<QKeySequence>{Sequence("Ctrl+Shift+F")}, "empty file resets overrides");
	const QString user = QStringLiteral("user_menu");
	QVector<ShortcutConfig::Definition> external = {
		{user, QStringLiteral("shell_0"), normal, {Sequence("F7")}, 1, 1, ShortcutConfig::Source::External}
	};
	ok &= Check(config.replaceExternal(external, &error), "install user menu shortcut");
	ok &= Check(config.bindings(main, fixed) == QList<QKeySequence>{Sequence("F10")}, "retain fixed shortcut after user menu update");
	external[0].defaults = {Sequence("F10")};
	ok &= Check(!config.replaceExternal(external, &error) && error.contains(QStringLiteral("fixed")),
				"reject user menu conflict with retained fixed shortcut");
	external[0].defaults = {Sequence("Ctrl+F")};
	ok &= Check(!config.replaceExternal(external, &error) && !error.isEmpty(), "reject conflicting user menu edit");
	ok &= Check(config.bindings(user, QStringLiteral("shell_0")) == QList<QKeySequence>{Sequence("F7")}, "rejected edit keeps previous menu shortcut");
	external[0].defaults = {Sequence("F8")};
	ok &= Check(config.replaceExternal(external, &error), "accept nonconflicting user menu edit");
	ok &= Check(config.bindings(user, QStringLiteral("shell_0")) == QList<QKeySequence>{Sequence("F8")}, "apply user menu edit");
	return ok ? 0 : 1;
}
