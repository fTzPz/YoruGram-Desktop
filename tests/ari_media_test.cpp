#include "settings/sections/ari_media_dialog.h"
#include <QtCore/QTemporaryDir>
#include <QtWidgets/QApplication>
#include <QtWidgets/QPushButton>

int main(int argc, char **argv) {
	QApplication app(argc, argv);
	QTemporaryDir directory;
	if (!directory.isValid()) return 1;
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
	using namespace AriMedia;
	if (allowed(Direct) || !allowed(Group) || !allowed(Channel)) return 2;
	QWidget parent;
	configure(&parent, true);
	auto dialog = parent.findChild<QDialog*>();
	if (!dialog) return 3;
	const auto boxes = dialog->findChildren<QCheckBox*>();
	if (boxes.size() != 3 || boxes[0]->isChecked()) return 4;
	boxes[0]->click();
	boxes[1]->click();
	const auto buttons = dialog->findChild<QDialogButtonBox*>();
	if (!buttons) return 5;
	buttons->button(QDialogButtonBox::Ok)->click();
	if (!allowed(Direct) || allowed(Group) || !allowed(Channel) || readMask() != 5) return 6;
	if (save(-1) || save(8) || readMask() != 5) return 7;
	for (int i = 0; i <= 7; ++i) {
		if (!save(i) || readMask() != i || allowed(Direct) != bool(i & 1)
			|| allowed(Group) != bool(i & 2) || allowed(Channel) != bool(i & 4)) return 8;
	}
	QSettings prefs(QSettings::IniFormat, QSettings::UserScope,
		QStringLiteral("AriGram"), QStringLiteral("Playback"));
	prefs.setValue(QStringLiteral("autoplay"), 9);
	prefs.sync();
	return (readMask() == kDefault) ? 0 : 9;
}
