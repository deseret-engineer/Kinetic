import QtQuick
import QtQuick.Dialogs

// The file dialog behind an image setting's Choose… button (SettingRow loads it, so that a shell
// without Qt's dialogs only loses the button: typing a path or dropping an image still works).
FileDialog {
  fileMode: FileDialog.OpenFile
  nameFilters: ["Images (*.png *.jpg *.jpeg *.webp)"]
}
