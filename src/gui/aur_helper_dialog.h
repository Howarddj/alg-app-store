#ifndef AUR_HELPER_DIALOG_H
#define AUR_HELPER_DIALOG_H

class QWidget;

/**
 * @brief Makes sure an AUR helper is chosen before an AUR operation.
 *
 * When both yay and paru are installed and the user hasn't saved a choice, asks
 * which one to use (with an option to remember it). Otherwise does nothing.
 *
 * @return false if the user cancelled, true to go ahead.
 */
bool chooseAurHelper(QWidget* parent);

#endif // AUR_HELPER_DIALOG_H
