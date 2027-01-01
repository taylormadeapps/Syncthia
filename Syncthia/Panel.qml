import QtQuick
import "SyncthiaNative" as Sync

Rectangle {
    id: panel
    required property string command
    // Audacity takes the initial content size from the form's root item.
    width: 452
    height: 446
    color: "#1c2129"

    function dismiss() {
        if (parent && typeof parent.closeRequested === "function")
            parent.closeRequested()
        else if (Window.window)
            Window.window.close()
    }

    // Audacity may retain hidden viewers. Each visible instance owns only
    // its draft. The engine singleton owns the service and all live inputs.
    Loader {
        anchors.fill: parent
        active: visible && Window.window !== null && Window.window.visible
        sourceComponent: Component {
            Item {
                Component.onCompleted: {
                    if (panel.command === "Stop") {
                        Sync.Daemon.stop()
                        Qt.callLater(panel.dismiss)
                    } else if (panel.command === "Start" && Sync.Daemon.start()) {
                        Qt.callLater(panel.dismiss)
                    } else {
                        Sync.Daemon.refresh()
                        editor.active = true
                    }
                }
                Loader {
                    id: editor
                    anchors.fill: parent
                    active: false
                    sourceComponent: Properties { onDismiss: panel.dismiss() }
                }
            }
        }
    }
}
