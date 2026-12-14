#include "Shortcuts.h"
#include "MenuData.h"
#include "Settings.h"
#include "UserCommands.h"

#include <QAction>
#include <QAbstractButton>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMap>
#include <QMessageBox>
#include <QSet>
#include <QShortcut>
#include <QWidget>

#include <memory>

namespace {

std::unique_ptr<ShortcutConfig> Configuration;
QSet<QKeySequence> MainActionSequences;
QSet<QKeySequence> UserMenuSequences;

constexpr quint64 EditorScope = 1 << 0;
constexpr quint64 FindDialogScope = 1 << 1;
constexpr quint64 ReplaceDialogScope = 1 << 2;
constexpr quint64 FilterDialogScope = 1 << 3;
constexpr quint64 ExecuteDialogScope = 1 << 4;
constexpr quint64 IncrementalSearchScope = 1 << 5;
constexpr quint64 ElidedLabelScope = 1 << 6;
constexpr quint64 MainWindowScopes = EditorScope | IncrementalSearchScope | ElidedLabelScope;

QKeySequence MainSequence(const char *text) {
	return QKeySequence(QCoreApplication::translate("MainWindow", text));
}

QList<QKeySequence> WithAnyModifiers(Qt::Key key) {
	QList<QKeySequence> sequences;
	const Qt::KeyboardModifier modifiers[] = {
		Qt::ShiftModifier, Qt::ControlModifier, Qt::AltModifier, Qt::MetaModifier
	};
	for (int mask = 0; mask < 16; ++mask) {
		Qt::KeyboardModifiers selected;
		for (int i = 0; i < 4; ++i) {
			if (mask & (1 << i)) {
				selected |= modifiers[i];
			}
		}
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		sequences.append(QKeySequence(QKeyCombination(selected, key)));
#else
		sequences.append(QKeySequence(static_cast<int>(selected) | key));
#endif
	}
	return sequences;
}

void AddUserMenuDefinitions(QVector<ShortcutConfig::Definition> &definitions,
							const std::vector<MenuData> &items, const QString &name, bool shell) {
	QMap<QString, int> occurrences;
	for (const MenuData &data : items) {
		const MenuItem &item = data.item;
		if (item.shortcut.isEmpty()) {
			continue;
		}
		const QString command = item.cmd.trimmed();
		if (!shell && (command == QStringLiteral("cut_clipboard()") ||
					   command == QStringLiteral("copy_clipboard()") ||
					   command == QStringLiteral("paste_clipboard()") ||
					   command == QStringLiteral("undo()") ||
					   command == QStringLiteral("redo()"))) {
			continue;
		}
		// Keep identities stable across row moves while distinguishing duplicate bindings.
		const QString sequence = item.shortcut.toString(QKeySequence::PortableText);
		const int occurrence = occurrences[sequence]++;
		QString sequenceId = sequence;
		sequenceId.replace(QLatin1String("%"), QLatin1String("%25"));
		sequenceId.replace(QLatin1String("."), QLatin1String("%2E"));
		const QString id = name + QLatin1Char('_') + sequenceId +
						   QLatin1Char('_') + QString::number(occurrence);
		definitions.append({QStringLiteral("user_menu"), id,
							QStringLiteral("normal"), {item.shortcut}, MainWindowScopes, 4, false});
	}
}

void SetUserMenuSequences(const std::vector<MenuData> &shell, const std::vector<MenuData> &macro,
						  const std::vector<MenuData> &background) {
	UserMenuSequences.clear();
	for (const std::vector<MenuData> *items : {&shell, &macro, &background}) {
		for (const MenuData &data : *items) {
			if (!data.item.shortcut.isEmpty()) {
				UserMenuSequences.insert(data.item.shortcut);
			}
		}
	}
}

}

QString Shortcuts::ActionId(const QAction *action) {
	return action->property("shortcutId").toString();
}

void Shortcuts::Initialize(const QList<QAction *> &actions, QWidget *parent) {
	if (Configuration) {
		return;
	}

	QVector<ShortcutConfig::Definition> definitions = TextAreaDefinitions(EditorScope);
	const QString main = QStringLiteral("main_window");
	const QString normal = QStringLiteral("normal");
	const QString inverse = QStringLiteral("inverse");
	for (const QAction *action : actions) {
		const QString id = ActionId(action);
		if (id.isEmpty() || id == QLatin1String("mark") || id == QLatin1String("goto_mark")) {
			continue;
		}
		definitions.append({main, id, normal, action->shortcuts(), MainWindowScopes, 4});
	}

	struct Inverse {
		const char *command;
		const char *sequence;
	};
	static const Inverse inverses[] = {
		{"shift_left", "Ctrl+Shift+9"},
		{"shift_right", "Ctrl+Shift+0"},
		{"find", "Ctrl+Shift+F"},
		{"find_again", "Ctrl+Shift+G"},
		{"find_selection", "Ctrl+Shift+H"},
		{"find_incremental", "Ctrl+Shift+I"},
		{"replace", "Ctrl+Shift+R"},
		{"replace_find_again", "Ctrl+Shift+T"},
		{"replace_again", "Alt+Shift+T"},
		{"goto_matching", "Ctrl+Shift+M"},
		{"open_selected", "Ctrl+Shift+Y"},
	};
	for (const Inverse &item : inverses) {
		definitions.append({main, QString::fromLatin1(item.command), inverse, {MainSequence(item.sequence)}, MainWindowScopes, 1});
	}
	definitions.append({main, QStringLiteral("mark"), normal, {MainSequence("Alt+M")}, MainWindowScopes, 1});
	definitions.append({main, QStringLiteral("goto_mark"), normal, {MainSequence("Alt+G")}, MainWindowScopes, 1});
	definitions.append({main, QStringLiteral("goto_mark"), inverse, {MainSequence("Shift+Alt+G")}, MainWindowScopes, 1});
	definitions.append({main, QStringLiteral("next_document"), normal, {MainSequence("Ctrl+PgDown")}, MainWindowScopes, 1});
	definitions.append({main, QStringLiteral("previous_document"), normal, {MainSequence("Ctrl+PgUp")}, MainWindowScopes, 1});
	definitions.append({main, QStringLiteral("last_document"), normal, {MainSequence("Alt+Home")}, MainWindowScopes, 1});
	const auto addDialog = [&definitions, &normal](const QString &context, quint64 scope) {
		definitions.append({context, QStringLiteral("previous_history"), normal, WithAnyModifiers(Qt::Key_Up), scope, 1});
		definitions.append({context, QStringLiteral("next_history"), normal, WithAnyModifiers(Qt::Key_Down), scope, 1});
	};
	const QString findDialog = QStringLiteral("find_dialog");
	const QString replaceDialog = QStringLiteral("replace_dialog");
	addDialog(findDialog, FindDialogScope);
	addDialog(replaceDialog, ReplaceDialogScope);
	addDialog(QStringLiteral("filter_dialog"), FilterDialogScope);
	addDialog(QStringLiteral("execute_dialog"), ExecuteDialogScope);
	addDialog(QStringLiteral("incremental_search"), IncrementalSearchScope);
	definitions.append({QStringLiteral("incremental_search"), QStringLiteral("cancel"), normal,
						WithAnyModifiers(Qt::Key_Escape), IncrementalSearchScope, 1});
	definitions.append({findDialog, QStringLiteral("find"), normal,
						{QKeySequence(QCoreApplication::translate("DialogFind", "Return"))}, FindDialogScope, 1});
	definitions.append({findDialog, QStringLiteral("cancel"), normal,
						{QKeySequence(QCoreApplication::translate("DialogFind", "Esc"))}, FindDialogScope, 1});
	definitions.append({replaceDialog, QStringLiteral("replace"), normal,
						{QKeySequence(QCoreApplication::translate("DialogReplace", "Return"))}, ReplaceDialogScope, 1});
	definitions.append({replaceDialog, QStringLiteral("cancel"), normal,
						{QKeySequence(QCoreApplication::translate("DialogReplace", "Esc"))}, ReplaceDialogScope, 1});
	definitions.append({QStringLiteral("elided_label"), QStringLiteral("copy"), normal,
						QKeySequence::keyBindings(QKeySequence::Copy), ElidedLabelScope, 1});
	AddUserMenuDefinitions(definitions, ShellMenuData, QStringLiteral("shell"), true);
	AddUserMenuDefinitions(definitions, MacroMenuData, QStringLiteral("macro"), false);
	AddUserMenuDefinitions(definitions, BGMenuData, QStringLiteral("background"), false);

	Configuration = std::make_unique<ShortcutConfig>(definitions);
	QString error;
	if (!Configuration->load(Settings::ShortcutFile(), &error)) {
		qWarning("NEdit: Invalid shortcut configuration: %s", qPrintable(error));
		QMessageBox::warning(parent, QCoreApplication::translate("Shortcuts", "Invalid Shortcut Configuration"),
							 QCoreApplication::translate("Shortcuts", "Unable to load shortcuts from %1:\n%2\n\nDefault shortcuts will be used.")
								 .arg(Settings::ShortcutFile(), error));
	}
	ApplyTextAreaBindings(*Configuration);
	for (const QAction *action : actions) {
		const QString id = ActionId(action);
		if (!id.isEmpty() && id != QLatin1String("mark") && id != QLatin1String("goto_mark")) {
			for (const QKeySequence &sequence : Configuration->bindings(main, id)) {
				MainActionSequences.insert(sequence);
			}
		}
	}
	SetUserMenuSequences(ShellMenuData, MacroMenuData, BGMenuData);
}

QList<QKeySequence> Shortcuts::Bindings(const QString &context, const QString &command, const QString &variant) {
	Q_ASSERT(Configuration);
	return Configuration->bindings(context, command, variant);
}

bool Shortcuts::Matches(const QString &context, const QString &command, const QKeyEvent *event) {
	const QList<QKeySequence> sequences = Bindings(context, command);
	const Qt::KeyboardModifiers modifiers = event->modifiers() &
		(Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const QKeySequence sequence(QKeyCombination(modifiers, static_cast<Qt::Key>(event->key())));
#else
	const QKeySequence sequence(event->key() | static_cast<int>(modifiers));
#endif
	return sequences.contains(sequence);
}

bool Shortcuts::IsActionShortcut(const QKeySequence &sequence) {
	return MainActionSequences.contains(sequence) || UserMenuSequences.contains(sequence);
}

void Shortcuts::ApplyButton(QAbstractButton *button, const QString &context, const QString &command) {
	const QList<QKeySequence> sequences = Bindings(context, command);
	button->setShortcut(sequences.isEmpty() ? QKeySequence() : sequences.front());
	for (int i = 1; i < sequences.size(); ++i) {
		auto shortcut = new QShortcut(sequences[i], button);
		QObject::connect(shortcut, &QShortcut::activated, button, &QAbstractButton::click);
	}
}

bool Shortcuts::UpdateUserMenus(const std::vector<MenuData> &shell, const std::vector<MenuData> &macro,
								const std::vector<MenuData> &background, QString *error) {
	Q_ASSERT(Configuration);
	QVector<ShortcutConfig::Definition> definitions;
	AddUserMenuDefinitions(definitions, shell, QStringLiteral("shell"), true);
	AddUserMenuDefinitions(definitions, macro, QStringLiteral("macro"), false);
	AddUserMenuDefinitions(definitions, background, QStringLiteral("background"), false);
	if (!Configuration->replaceExternal(definitions, error)) {
		return false;
	}
	SetUserMenuSequences(shell, macro, background);
	return true;
}
