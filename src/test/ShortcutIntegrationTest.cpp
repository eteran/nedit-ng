#include "DialogFind.h"
#include "DocumentWidget.h"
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
	const bool conflict = app.arguments().contains(QStringLiteral("conflict"));
	const bool menus = app.arguments().contains(QStringLiteral("menus"));
	bool warningShown = false;
	if (menus && !Check(WriteConfig(directory.filePath(QStringLiteral("shell.yaml")),
									"---\nname: first\nshortcut: F8\ncommand: echo first\n"
									"---\nname: second\nshortcut: F8\ncommand: echo second\n"),
						"write existing overlapping user menu shortcuts")) {
		return 1;
	}
	if (conflict) {
		if (!Check(WriteConfig(directory.filePath(QStringLiteral("shortcuts.yaml")),
							   "main_window:\n  find: [F8]\ntext_area:\n  forward_character: [F8]\n"),
				   "write conflicting configuration")) {
			return 1;
		}
		QTimer::singleShot(0, [&warningShown]() {
			if (auto message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
				warningShown = message->text().contains(QStringLiteral("conflict"));
				message->accept();
			}
		});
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
	window->show();
	window->activateWindow();
	TextArea *area = window->currentDocument()->firstPane();
	area->setFocus();
	QTest::qWait(100);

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
