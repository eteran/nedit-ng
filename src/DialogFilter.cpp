
#include "DialogFilter.h"
#include "Shortcuts.h"

#include <QKeyEvent>

/**
 * @brief Constructor for DialogFilter class
 *
 * @param parent The parent widget, defaults to nullptr
 * @param f The window flags, defaults to Qt::WindowFlags()
 */
DialogFilter::DialogFilter(QWidget *parent, Qt::WindowFlags f)
	: Dialog(parent, f) {
	ui.setupUi(this);
	ui.textFilter->installEventFilter(this);

	Dialog::shrinkToFit(this);

	// seed the history with a blank string, makes later logic simpler
	history_ << QStringLiteral("");
}

/**
 * @brief Handles key press events for the filter text input.
 * This method allows the user to navigate through filter history using the up and down arrow keys.
 * If the up arrow is pressed, it retrieves the previous filter from history.
 * If the down arrow is pressed, it retrieves the next filter in history.
 *
 * @param event The key event that was pressed.
 */
bool DialogFilter::eventFilter(QObject *object, QEvent *ev) {
	if (object == ui.textFilter && ev->type() == QEvent::KeyPress) {
		auto event = static_cast<QKeyEvent *>(ev);
		int index = historyIndex_;

		const bool previous = Shortcuts::Matches(QStringLiteral("filter_dialog"), QStringLiteral("previous_history"), event);
		const bool next = Shortcuts::Matches(QStringLiteral("filter_dialog"), QStringLiteral("next_history"), event);
		if (!previous && !next) {
			return false;
		}

		index += previous ? 1 : -1;

		// if the index is out of range, beep and return
		if (index < 0 || index >= history_.size()) {
			QApplication::beep();
			return true;
		}

		ui.textFilter->setText(history_[index]);
		historyIndex_ = index;
		return true;
	}

	return Dialog::eventFilter(object, ev);
}

/**
 * @brief Handles the show event for the dialog.
 * This method resets the filter text and history index to allow for a fresh start each time the dialog is shown.
 *
 * @param event The show event that is triggered when the dialog is displayed.
 */
void DialogFilter::showEvent(QShowEvent *event) {
	historyIndex_ = 0;
	ui.textFilter->setText(QString());
	Dialog::showEvent(event);
}

/**
 * @brief Returns the current text from the filter input field.
 *
 * @return The text currently entered in the filter input field.
 */
QString DialogFilter::currentText() const {
	return ui.textFilter->text();
}

/**
 * @brief Adds a new item to the filter history.
 *
 * @param s The filter text to add to the history.
 */
void DialogFilter::addHistoryItem(const QString &s) {
	if (!s.isEmpty()) {
		history_.insert(1, s);
	}
}
