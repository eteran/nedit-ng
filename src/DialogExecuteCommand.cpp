
#include "DialogExecuteCommand.h"
#include "Shortcuts.h"

#include <QKeyEvent>

/**
 * @brief Constructor for DialogExecuteCommand class
 *
 * @param parent The parent widget, defaults to nullptr
 * @param f The window flags, defaults to Qt::WindowFlags()
 */
DialogExecuteCommand::DialogExecuteCommand(QWidget *parent, Qt::WindowFlags f)
	: Dialog(parent, f) {
	ui.setupUi(this);
	ui.textCommand->installEventFilter(this);

	Dialog::shrinkToFit(this);

	// seed the history with a blank string, makes later logic simpler
	history_ << QStringLiteral("");
}

/**
 * @brief Handles key press events for the command text input.
 * This method allows the user to navigate through command history using the up and down arrow keys.
 * If the up arrow is pressed, it retrieves the previous command from history.
 * If the down arrow is pressed, it retrieves the next command in history.
 * If the key pressed is not an arrow key, it passes the event to the base class for default handling.
 *
 * @param event The key event that was pressed.
 */
bool DialogExecuteCommand::eventFilter(QObject *object, QEvent *ev) {
	if (object == ui.textCommand && ev->type() == QEvent::KeyPress) {
		auto event = static_cast<QKeyEvent *>(ev);
		int index = historyIndex_;

		const bool previous = Shortcuts::Matches(QStringLiteral("execute_dialog"), QStringLiteral("previous_history"), event);
		const bool next = Shortcuts::Matches(QStringLiteral("execute_dialog"), QStringLiteral("next_history"), event);
		if (!previous && !next) {
			return false;
		}

		index += previous ? 1 : -1;

		// if the index is out of range, beep and return
		if (index < 0 || index >= history_.size()) {
			QApplication::beep();
			return true;
		}

		ui.textCommand->setText(history_[index]);
		historyIndex_ = index;
		return true;
	}

	return Dialog::eventFilter(object, ev);
}

/**
 * @brief Handles the show event for the dialog.
 * This method resets the command history index to 0 and clears the command text input.
 *
 * @param event The show event that triggered this method.
 */
void DialogExecuteCommand::showEvent(QShowEvent *event) {
	Dialog::showEvent(event);
	historyIndex_ = 0;
	ui.textCommand->setText(QString());
	ui.textCommand->setFocus();
}

/**
 * @brief Adds a command to the history.
 *
 * @param string The command string to be added to the history.
 */
void DialogExecuteCommand::addHistoryItem(const QString &s) {
	if (!s.isEmpty()) {
		history_.insert(1, s);
	}
}

/**
 * @brief Returns the current text in the command input field.
 *
 * @return The current text in the command input field.
 */
QString DialogExecuteCommand::currentText() const {
	return ui.textCommand->text();
}
