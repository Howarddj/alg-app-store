#include "aur_helper_dialog.h"
#include "../core/package_manager.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QRadioButton>
#include <QVBoxLayout>

bool chooseAurHelper(QWidget* parent) {
    auto& pm = PackageManager::instance();
    if (!pm.shouldAskForAurHelper()) {
        return true;
    }

    QDialog dialog(parent);
    dialog.setWindowTitle("Choose AUR Helper");

    auto* layout = new QVBoxLayout(&dialog);
    auto* label = new QLabel(
        "Both yay and paru are installed.\n"
        "Which one should the App Store use for AUR packages?", &dialog);
    label->setWordWrap(true);
    layout->addWidget(label);

    auto* group = new QButtonGroup(&dialog);
    const PackageManager::Helper current = pm.getHelper();
    for (auto helper : pm.availableAurHelpers()) {
        auto* button = new QRadioButton(PackageManager::helperName(helper), &dialog);
        button->setChecked(helper == current);
        group->addButton(button, static_cast<int>(helper));
        layout->addWidget(button);
    }
    if (!group->checkedButton() && !group->buttons().isEmpty()) {
        group->buttons().first()->setChecked(true);
    }

    auto* remember = new QCheckBox("Remember my choice (change it in Settings)", &dialog);
    remember->setChecked(true);
    layout->addSpacing(8);
    layout->addWidget(remember);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }

    const auto chosen = static_cast<PackageManager::Helper>(group->checkedId());
    if (remember->isChecked()) {
        pm.setSavedAurHelper(chosen);
    } else {
        pm.setAurHelper(chosen);
    }
    return true;
}
