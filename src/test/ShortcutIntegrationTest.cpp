#include "DialogFind.h"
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
		QByteArray contents = "main_window:\n  find: [F8]\n";
		if (incrementalConflict) {
			contents += "incremental_search:\n  previous_history: [F8]\n";
		} else if (labelConflict) {
			contents += "elided_label:\n  copy: [F8]\n";
		} else {
			contents += "text_area:\n  forward_character: [F8]\n";
		}
		if (!Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")), contents),
				   "write conflicting configuration")) {
			return 1;
		}
	}
	if (conflict || contexts) {
		QTimer::singleShot(0, [&warningShown]() {
			if (auto message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				warningShown = message->text().contains(QStringLiteral("conflict"));
				message->accept();
			}
		});
	}
	if (contexts && !Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
									   "text_area:\n  forward_character: [F6]\n"
									   "incremental_search:\n  previous_history: [F6]\n"
									   "elided_label:\n  copy: [F6]\n"),
						   "write bindings for disjoint focus contexts")) {
		return 1;
	}
	if (menuConflict && !Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
										  "incremental_search:\n  previous_history: [F6]\n"),
							   "write incremental search binding")) {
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
									"text_area:\n  forward_character: [F6]\n  backward_character: []\n"
									"find_dialog:\n  find: [F7]\n  cancel: [F5]\n  previous_history: [F11]\n"),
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
		MenuData conflictingItem;
		conflictingItem.item.shortcut = QKeySequence(QStringLiteral("F6"));
		shell.push_back(std::move(conflictingItem));
		QString error;
		return Check(!Shortcuts::UpdateUserMenus(shell, MacroMenuData, BGMenuData, &error) &&
						 error.contains(QStringLiteral("incremental_search")),
					 "reject user-menu conflict with incremental search") ? 0 : 1;
	}
	window->show();
	window->activateWindow();
	TextArea *area = window->currentDocument()->firstPane();
	area->setFocus();
	QTest::qWait(100);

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
		QTest::keyClick(input, Qt::Key_F6);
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
		!Check(!conflict || warningShown, "warn and retain defaults after conflict")) {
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
	if (!Check(button && input && button->shortcut() == QKeySequence(QStringLiteral("F7")),
			   "apply dialog button shortcut")) {
		return 1;
	}
	Search::SaveSearchHistory(QStringLiteral("needle"), QString(), SearchType::Literal, false);
	input->setFocus();
	input->setText(QStringLiteral("unchanged"));
	QTest::keyClick(input, Qt::Key_Up);
	if (!Check(input->text() == QStringLiteral("unchanged"), "remove old history binding")) {
		return 1;
	}
	QTest::keyClick(input, Qt::Key_F11);
	if (!Check(input->text() == QStringLiteral("needle"), "activate remapped history binding")) {
		return 1;
	}
	QTest::keyClick(input, Qt::Key_F5);
	QTest::qWait(150);
	return Check(!dialog->isVisible(), "activate remapped cancel button") ? 0 : 1;
}
