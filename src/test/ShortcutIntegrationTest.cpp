#include "DialogExecuteCommand.h"
#include "DialogFilter.h"
#include "DialogFind.h"
#include "DialogReplace.h"
#include "DocumentWidget.h"
#include "ElidedLabel.h"
#include "Main.h"
#include "MainWindow.h"
#include "MenuData.h"
#include "Search.h"
#include "Shortcuts.h"
#include "TextArea.h"
#include "TextBuffer.h"
#include "UserCommands.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>

#include <cstdio>
#include <utility>
#include <vector>

bool IsServer = false;

namespace {

bool Check(bool condition, const char *description) {
	if (!condition) {
		std::fprintf(stderr, "FAILED: %s\n", description);
	}
	return condition;
}

bool WriteConfig(const QString &path, const QByteArray &contents) {
	QFile file(path);
	return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

}

int main(int argc, char **argv) {
	QTemporaryDir directory;
	if (!Check(directory.isValid(), "create temporary configuration directory")) {
		return 1;
	}
	qputenv("NEDIT_NG_HOME", directory.path().toUtf8());
	QApplication app(argc, argv);
	const bool remap = app.arguments().contains(QStringLiteral("remap"));
	const bool contexts = app.arguments().contains(QStringLiteral("contexts"));
	const bool incrementalConflict = app.arguments().contains(QStringLiteral("incremental-conflict"));
	const bool labelConflict = app.arguments().contains(QStringLiteral("label-conflict"));
	const bool conflict = app.arguments().contains(QStringLiteral("conflict")) || incrementalConflict || labelConflict;
	const bool dialogConfig = app.arguments().contains(QStringLiteral("dialog-config"));
	const bool incrementalConfig = app.arguments().contains(QStringLiteral("incremental-config"));
	const bool invalidFixedConfig = dialogConfig || incrementalConfig;
	const bool fixed = app.arguments().contains(QStringLiteral("fixed"));
	const bool menus = app.arguments().contains(QStringLiteral("menus"));
	const bool menuConflict = app.arguments().contains(QStringLiteral("menu-conflict"));
	const bool reverse = app.arguments().contains(QStringLiteral("reverse"));
	const bool reverseRemap = app.arguments().contains(QStringLiteral("reverse-remap"));
	bool warningShown = false;
	if (menus && !Check(WriteConfig(directory.filePath(QStringLiteral("shell.yaml")),
									"---\nname: first\nshortcut: F8\ncommand: echo first\n"
									"---\nname: second\nshortcut: F8\ncommand: echo second\n"),
						"write existing overlapping user menu shortcuts")) {
		return 1;
	}
	if (conflict) {
		QByteArray contents = incrementalConflict ? "main_window:\n  find: [Ctrl+Up]\n" : "main_window:\n  find: [F8]\n";
		if (labelConflict) {
			contents += "elided_label:\n  copy: [F8]\n";
		} else if (!incrementalConflict) {
			contents += "text_area:\n  forward_character: [F8]\n";
		}
		if (!Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")), contents),
				   "write conflicting configuration")) {
			return 1;
		}
	}
	if (conflict || contexts || invalidFixedConfig) {
		QTimer::singleShot(0, [&warningShown, dialogConfig, incrementalConfig]() {
			if (auto message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				const QString expected = dialogConfig ? QStringLiteral("Unknown context") :
					incrementalConfig ? QStringLiteral("fixed") : QStringLiteral("conflict");
				warningShown = message->text().contains(expected);
				message->accept();
			}
		});
	}
	if (invalidFixedConfig) {
		QByteArray contents = "main_window:\n  find: [F8]\n";
		contents += dialogConfig ? "find_dialog:\n  find: [F7]\n" : "incremental_search:\n  cancel: [F7]\n";
		if (!Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")), contents),
				   "write invalid fixed shortcut override")) {
			return 1;
		}
	}
	if (contexts && !Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
									   "text_area:\n  forward_character: [F6]\n"
									   "elided_label:\n  copy: [F6]\n"),
						   "write bindings for disjoint focus contexts")) {
		return 1;
	}
	if (reverseRemap && !Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
										   "main_window:\n  replace_find_again:\n    inverse: [F8]\n"
										   "  replace_again:\n    inverse: [F9]\n"),
							   "write reverse-replace overrides")) {
		return 1;
	}
	if (remap && !Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
									"main_window:\n  find:\n    normal: [F8, F12]\n    inverse: [F9]\n  mark: [F2]\n  copy: []\n"
									"text_area:\n  forward_character: [F6]\n  backward_character: []\n"),
						"write remapped configuration")) {
		return 1;
	}

	Main main({QStringLiteral("nedit-ng")});
	MainWindow *window = MainWindow::firstWindow();
	if (!Check(window && window->currentDocument(), "create initial window")) {
		return 1;
	}
	if (menus) {
		if (!Check(ShellMenuData.size() == 2, "load existing user menu")) {
			return 1;
		}
		std::vector<MenuData> items;
		items.push_back(MenuData{});
		for (const MenuData &data : ShellMenuData) {
			items.push_back({data.item, nullptr});
		}
		QString error;
		if (!Check(Shortcuts::UpdateUserMenus(items, MacroMenuData, BGMenuData, &error),
				   "preserve existing overlaps when menu rows move")) {
			std::fprintf(stderr, "%s\n", qPrintable(error));
			return 1;
		}
		items.push_back({ShellMenuData.front().item, nullptr});
		return Check(!Shortcuts::UpdateUserMenus(items, MacroMenuData, BGMenuData, &error) && !error.isEmpty(),
					 "reject a newly introduced user menu conflict") ? 0 : 1;
	}
	if (menuConflict) {
		std::vector<MenuData> shell;
		for (const MenuData &data : ShellMenuData) {
			shell.push_back({data.item, nullptr});
		}
		QString error;
		if (!Check(Shortcuts::UpdateUserMenus(shell, MacroMenuData, BGMenuData, &error),
				   "retain fixed keys after a user-menu update")) {
			return 1;
		}
		MenuData conflictingItem;
		conflictingItem.item.shortcut = QKeySequence(QStringLiteral("Ctrl+Up"));
		shell.push_back(std::move(conflictingItem));
		return Check(!Shortcuts::UpdateUserMenus(shell, MacroMenuData, BGMenuData, &error) &&
						 error.contains(QStringLiteral("incremental_search")),
					 "reject user-menu conflict with incremental search") ? 0 : 1;
	}
	window->show();
	window->activateWindow();
	TextArea *area = window->currentDocument()->firstPane();
	area->setFocus();
	QTest::qWait(100);

	if (fixed) {
		Search::SaveSearchHistory(QStringLiteral("needle"), QStringLiteral("replacement"), SearchType::Literal, false);
		QTest::keyClick(area, Qt::Key_I, Qt::ControlModifier);
		QLineEdit *incremental = window->findChild<QLineEdit *>(QStringLiteral("editIFind"));
		if (!Check(incremental && incremental->hasFocus(), "focus incremental search")) {
			return 1;
		}
		for (Qt::KeyboardModifiers modifiers : {Qt::KeyboardModifiers(Qt::ShiftModifier),
											   Qt::KeyboardModifiers(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)}) {
			QTest::keyClick(incremental, Qt::Key_Up, modifiers);
			if (!Check(incremental->text() == QStringLiteral("needle"), "fixed incremental previous history")) {
				return 1;
			}
			QTest::keyClick(incremental, Qt::Key_Down, modifiers);
			if (!Check(incremental->text().isEmpty(), "fixed incremental next history")) {
				return 1;
			}
		}
		QTest::keyClick(incremental, Qt::Key_Escape, Qt::ShiftModifier);
		if (!Check(!incremental->hasFocus(), "fixed incremental cancel with modifiers")) {
			return 1;
		}

		const auto checkHistory = [](QLineEdit *input, const QString &value) {
			if (!Check(input, "find history input")) {
				return false;
			}
			input->setFocus();
			QTest::qWait(50);
			if (!Check(input->hasFocus(), "focus history input")) {
				std::fprintf(stderr, "%s has no focus\n", qPrintable(input->objectName()));
				return false;
			}
			for (Qt::KeyboardModifiers modifiers : {Qt::KeyboardModifiers(Qt::ShiftModifier),
												   Qt::KeyboardModifiers(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)}) {
				QTest::keyClick(input, Qt::Key_Up, modifiers);
				if (!Check(input->text() == value, "fixed previous history with modifiers")) {
					std::fprintf(stderr, "%s/%s: expected %s, got %s\n", input->window()->metaObject()->className(), qPrintable(input->objectName()),
								 qPrintable(value), qPrintable(input->text()));
					return false;
				}
				QTest::keyClick(input, Qt::Key_Down, modifiers);
				if (!Check(input->text().isEmpty(), "fixed next history with modifiers")) {
					return false;
				}
			}
			return true;
		};
		DialogFilter filter(window);
		filter.addHistoryItem(QStringLiteral("filter"));
		filter.show();
		filter.activateWindow();
		QTest::qWait(50);
		if (!checkHistory(filter.findChild<QLineEdit *>(QStringLiteral("textFilter")), QStringLiteral("filter"))) {
			return 1;
		}
		filter.hide();

		DialogExecuteCommand execute(window);
		execute.addHistoryItem(QStringLiteral("command"));
		execute.show();
		execute.activateWindow();
		QTest::qWait(50);
		if (!checkHistory(execute.findChild<QLineEdit *>(QStringLiteral("textCommand")), QStringLiteral("command"))) {
			return 1;
		}
		execute.hide();

		window->action_Find_Dialog(window->currentDocument(), Direction::Forward, SearchType::Literal, true);
		QTest::qWait(50);
		DialogFind *findDialog = window->findChild<DialogFind *>();
		if (!Check(findDialog, "open find dialog")) {
			return 1;
		}
		QLineEdit *findInput = findDialog->findChild<QLineEdit *>(QStringLiteral("textFind"));
		QPushButton *findButton = findDialog->findChild<QPushButton *>(QStringLiteral("buttonFind"));
		if (!checkHistory(findInput, QStringLiteral("needle")) ||
			!Check(findButton && findButton->shortcut() == QKeySequence(QStringLiteral("Return")), "fixed find Return")) {
			return 1;
		}
		findInput->setText(QStringLiteral("needle"));
		QObject::disconnect(findButton, nullptr, findDialog, nullptr);
		QSignalSpy findClicks(findButton, &QPushButton::clicked);
		QTest::keyClick(findInput, Qt::Key_Return);
		QTest::qWait(150);
		if (!Check(findClicks.count() == 1, "Return activates default find button")) {
			return 1;
		}
		QTest::keyClick(findInput, Qt::Key_Enter);
		QTest::qWait(150);
		if (!Check(findClicks.count() == 2, "keypad Enter activates default find button")) {
			return 1;
		}
		findButton->setEnabled(false);
		QTest::keyClick(findInput, Qt::Key_Return);
		if (!Check(findClicks.count() == 2, "disabled find button does not activate")) {
			return 1;
		}
		QTest::keyClick(findInput, Qt::Key_Escape);
		QTest::qWait(150);
		if (!Check(!findDialog->isVisible(), "Escape closes find dialog")) {
			return 1;
		}

		window->action_Replace_Dialog(window->currentDocument(), Direction::Forward, SearchType::Literal, true);
		QTest::qWait(50);
		DialogReplace *replaceDialog = window->findChild<DialogReplace *>();
		if (!Check(replaceDialog, "open replace dialog")) {
			return 1;
		}
		QLineEdit *replaceFind = replaceDialog->findChild<QLineEdit *>(QStringLiteral("textFind"));
		QLineEdit *replaceInput = replaceDialog->findChild<QLineEdit *>(QStringLiteral("textReplace"));
		QPushButton *replaceButton = replaceDialog->findChild<QPushButton *>(QStringLiteral("buttonReplace"));
		if (!checkHistory(replaceFind, QStringLiteral("needle")) ||
			!checkHistory(replaceInput, QStringLiteral("replacement")) ||
			!Check(replaceButton && replaceButton->shortcut() == QKeySequence(QStringLiteral("Return")), "fixed replace Return")) {
			return 1;
		}
		replaceFind->setText(QStringLiteral("needle"));
		QObject::disconnect(replaceButton, nullptr, replaceDialog, nullptr);
		QSignalSpy replaceClicks(replaceButton, &QPushButton::clicked);
		replaceFind->setFocus();
		QTest::keyClick(replaceFind, Qt::Key_Return);
		QTest::qWait(150);
		if (!Check(replaceClicks.count() == 1, "Return activates default replace button")) {
			return 1;
		}
		QTest::keyClick(replaceFind, Qt::Key_Enter);
		QTest::qWait(150);
		if (!Check(replaceClicks.count() == 2, "keypad Enter activates default replace button")) {
			return 1;
		}
		replaceButton->setEnabled(false);
		QTest::keyClick(replaceFind, Qt::Key_Return);
		if (!Check(replaceClicks.count() == 2, "disabled replace button does not activate")) {
			return 1;
		}
		QTest::keyClick(replaceFind, Qt::Key_Escape);
		QTest::qWait(150);
		return Check(!replaceDialog->isVisible(), "Escape closes replace dialog") ? 0 : 1;
	}

	if (contexts) {
		if (!Check(!warningShown, "accept bindings in disjoint focus contexts")) {
			return 1;
		}
		window->currentDocument()->buffer()->BufInsert(TextCursor(0), "abc");
		area->TextSetCursorPos(TextCursor(0));
		QTest::keyClick(area, Qt::Key_F6);
		if (!Check(area->cursorPos() == TextCursor(1), "dispatch shared key in editor")) {
			return 1;
		}
		QAction *split = window->findChild<QAction *>(QStringLiteral("action_Split_Pane"));
		if (!Check(split && split->isEnabled(), "find enabled split-pane action")) {
			return 1;
		}
		split->trigger();
		const std::vector<TextArea *> panes = window->currentDocument()->textPanes();
		if (!Check(panes.size() == 2, "create a second editor pane")) {
			return 1;
		}
		TextArea *secondPane = panes.back();
		secondPane->setFocus();
		secondPane->TextSetCursorPos(TextCursor(0));
		QTest::keyClick(secondPane, Qt::Key_F6);
		if (!Check(secondPane->cursorPos() == TextCursor(1), "dispatch shared key in split pane")) {
			return 1;
		}
		Search::SaveSearchHistory(QStringLiteral("abc"), QString(), SearchType::Literal, false);
		QTest::keyClick(secondPane, Qt::Key_I, Qt::ControlModifier);
		QLineEdit *input = window->findChild<QLineEdit *>(QStringLiteral("editIFind"));
		if (!Check(input && input->hasFocus(), "focus incremental search")) {
			return 1;
		}
		QTest::keyClick(input, Qt::Key_Up);
		if (!Check(input->text() == QStringLiteral("abc"), "dispatch shared key in incremental search")) {
			return 1;
		}
		ElidedLabel label(window);
		label.setTextInteractionFlags(Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse);
		label.resize(200, 30);
		label.setText(QStringLiteral("abc"));
		label.setSelection(0, 3);
		label.show();
		label.setFocus();
		QApplication::clipboard()->setText(QStringLiteral("unchanged"));
		QTest::keyClick(&label, Qt::Key_F6);
		return Check(QApplication::clipboard()->text() == QStringLiteral("abc"),
					 "dispatch shared key in elided label") ? 0 : 1;
	}
	if (reverse || reverseRemap) {
		TextBuffer *buffer = window->currentDocument()->buffer();
		buffer->BufInsert(TextCursor(0), "a a a");
		area->TextSetCursorPos(TextCursor(3));
		Search::SaveSearchHistory(QStringLiteral("a"), QStringLiteral("b"), SearchType::Literal, false);
		QAction *replaceAgain = window->findChild<QAction *>(QStringLiteral("action_Replace_Again"));
		if (!Check(replaceAgain, "find replace-again action")) {
			return 1;
		}
		if (reverseRemap) {
			for (const QShortcut *shortcut : window->findChildren<QShortcut *>()) {
				if (!Check(shortcut->key() != QKeySequence(QStringLiteral("Ctrl+Shift+T")) &&
							   shortcut->key() != QKeySequence(QStringLiteral("Alt+Shift+T")),
						   "remove old inverse replace shortcuts")) {
					return 1;
				}
			}
		}
		const auto pressReplaceAgain = [&]() {
			if (reverseRemap) {
				QTest::keyClick(area, Qt::Key_F9);
			} else {
				QTest::keyClick(area, Qt::Key_T, Qt::AltModifier | Qt::ShiftModifier);
			}
		};
		replaceAgain->setEnabled(false);
		pressReplaceAgain();
		if (!Check(buffer->BufGetAll() == "a a a", "disabled inverse action does not replace text")) {
			return 1;
		}
		replaceAgain->setEnabled(true);
		if (reverseRemap) {
			QTest::keyClick(area, Qt::Key_F8);
		} else {
			QTest::keyClick(area, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
		}
		TextCursor start;
		TextCursor end;
		bool rectangular = false;
		int64_t rectStart = 0;
		int64_t rectEnd = 0;
		if (!Check(buffer->BufGetSelectionPos(&start, &end, &rectangular, &rectStart, &rectEnd) &&
					   start == TextCursor(2) && end == TextCursor(3),
				   "inverse replace-find searches backward")) {
			return 1;
		}
		buffer->BufUnselect();
		area->TextSetCursorPos(TextCursor(3));
		pressReplaceAgain();
		return Check(buffer->BufGetAll() == "a b a" && area->cursorPos() == TextCursor(2),
					 "inverse replace-again replaces backward") ? 0 : 1;
	}

	QAction *find = window->findChild<QAction *>(QStringLiteral("action_Find"));
	const QKeySequence expected = QKeySequence::fromString(remap ? QStringLiteral("F8") : QStringLiteral("Ctrl+F"));
	if (!Check(find && find->shortcut() == expected, "apply find shortcut") ||
		!Check(!(conflict || invalidFixedConfig) || warningShown, "warn and retain defaults after invalid configuration")) {
		return 1;
	}
	{
		MainWindow other;
		QAction *otherFind = other.findChild<QAction *>(QStringLiteral("action_Find"));
		if (!Check(otherFind && otherFind->shortcut() == expected, "apply shortcuts to another window")) {
			return 1;
		}
	}
	if (!remap && !conflict) {
		QAction *overtype = window->findChild<QAction *>(QStringLiteral("action_Overtype"));
		if (!Check(overtype && !window->currentDocument()->overstrike(), "initial overtype state")) {
			return 1;
		}
		QSignalSpy triggered(overtype, &QAction::triggered);
		QTest::keyClick(area, Qt::Key_Insert);
		if (!Check(triggered.count() == 1 && window->currentDocument()->overstrike(),
				   "preserve main-action precedence for an existing editor overlap")) {
			return 1;
		}
	}
	if (!remap) {
		return Check(find->text().contains(QStringLiteral("[Shift]")), "display default Shift variant") ? 0 : 1;
	}
	if (!Check(find->text().contains(QStringLiteral("F8")) && find->text().contains(QStringLiteral("F9")) &&
				   !find->text().contains(QStringLiteral("[Shift]")),
			   "display independent variants")) {
		return 1;
	}
	QAction *copy = window->findChild<QAction *>(QStringLiteral("action_Copy"));
	if (!Check(copy && copy->shortcuts().isEmpty(), "unbind a main-window action") ||
		!Check(find->shortcuts().contains(QKeySequence(QStringLiteral("F12"))), "install alternative shortcut")) {
		return 1;
	}

	QShortcut *inverse = nullptr;
	QShortcut *mark = nullptr;
	for (QShortcut *shortcut : window->findChildren<QShortcut *>()) {
		if (shortcut->key() == QKeySequence(QStringLiteral("F9"))) {
			inverse = shortcut;
		} else if (shortcut->key() == QKeySequence(QStringLiteral("F2, A"))) {
			mark = shortcut;
		}
	}
	if (!Check(inverse && mark, "install inverse and mark shortcuts")) {
		return 1;
	}
	QSignalSpy inverseSpy(inverse, &QShortcut::activated);
	QSignalSpy markSpy(mark, &QShortcut::activated);
	window->currentDocument()->buffer()->BufInsert(TextCursor(0), "abc");
	area->TextSetCursorPos(TextCursor(0));
	QTest::keyClick(area, Qt::Key_F2);
	QTest::keyClick(area, Qt::Key_A);
	if (!Check(markSpy.count() == 1, "activate remapped mark prefix")) {
		return 1;
	}
	QTest::keyClick(area, Qt::Key_F6);
	if (!Check(area->cursorPos() == TextCursor(1), "activate remapped editor command")) {
		return 1;
	}
	QTest::keyClick(area, Qt::Key_Left);
	if (!Check(area->cursorPos() == TextCursor(1), "unbind editor command")) {
		return 1;
	}
	QTest::keyClick(area, Qt::Key_F12);
	DialogFind *dialog = window->findChild<DialogFind *>();
	QCheckBox *backward = dialog ? dialog->findChild<QCheckBox *>(QStringLiteral("checkBackward")) : nullptr;
	if (!Check(dialog && dialog->isVisible() && backward && !backward->isChecked(),
			   "activate alternative normal find")) {
		return 1;
	}
	dialog->hide();
	window->activateWindow();
	area->setFocus();
	QTest::qWait(50);
	QTest::keyClick(area, Qt::Key_F9);
	if (!Check(inverseSpy.count() == 1 && dialog && dialog->isVisible() && backward && backward->isChecked(),
			   "activate inverse find in backward direction")) {
		return 1;
	}
	dialog->activateWindow();
	QTest::qWait(50);
	QPushButton *button = dialog->findChild<QPushButton *>(QStringLiteral("buttonFind"));
	QLineEdit *input = dialog->findChild<QLineEdit *>(QStringLiteral("textFind"));
	if (!Check(button && input && button->shortcut() == QKeySequence(QStringLiteral("Return")),
			   "preserve dialog button shortcut")) {
		return 1;
	}
	Search::SaveSearchHistory(QStringLiteral("needle"), QString(), SearchType::Literal, false);
	input->setFocus();
	input->setText(QStringLiteral("unchanged"));
	QTest::keyClick(input, Qt::Key_Up, Qt::ShiftModifier);
	if (!Check(input->text() == QStringLiteral("needle"), "activate fixed history binding with modifiers")) {
		return 1;
	}
	QTest::keyClick(input, Qt::Key_Escape);
	QTest::qWait(150);
	return Check(!dialog->isVisible(), "activate fixed cancel button") ? 0 : 1;
}
