import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "SyncthiaNative" as Sync

Item {
    id: form
    signal dismiss()
    readonly property color ink: "#f2f5fb"
    readonly property color muted: "#adb8c8"
    readonly property color accent: "#74e2c3"
    readonly property color field: "#11161d"
    readonly property color edge: "#495462"
    readonly property color amber: "#ffca85"
    readonly property int gap: 8
    readonly property int gutter: 22
    readonly property int rowHeight: 32
    readonly property int captionWidth: 106
    property string draftId: Sync.Daemon.portId
    readonly property bool valid: destination.currentIndex >= 0 && offset.acceptableInput
    readonly property int tenths: offset.acceptableInput ? Math.round(Number.fromLocaleString(Qt.locale(), offset.text) * 10) : -1
    readonly property bool changed: draftId !== Sync.Daemon.portId || tenths !== Sync.Daemon.delayTenths
    readonly property bool canApply: valid && changed && !Sync.Daemon.busy
    readonly property bool canStart: valid && !changed && !Sync.Daemon.busy

    function save() {
        if (!changed && offset.acceptableInput) return true
        return canApply && Sync.Daemon.apply(draftId, tenths)
    }
    component LabelText: Text {
        font.pixelSize: 13
        color: form.muted
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component ActionButton: Button {
        id: control
        property bool primary: false
        implicitHeight: form.rowHeight
        implicitWidth: Math.max(84, implicitContentWidth + 24)
        opacity: enabled ? 1 : 0.42
        contentItem: LabelText {
            text: control.text
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.Medium
            color: control.primary ? form.field : form.ink
        }
        background: Rectangle {
            radius: 6
            border.color: control.visualFocus ? form.ink : control.primary ? form.accent : form.edge
            color: control.primary ? (control.down ? "#56bcab" : form.accent)
                : control.down ? "#161d26" : control.hovered ? "#3c4756" : "#2c3541"
        }
    }
    component Readout: ColumnLayout {
        property string label
        property string reading
        spacing: 4
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        LabelText { text: parent.label; font.pixelSize: 12 }
        LabelText {
            Layout.fillWidth: true
            text: parent.reading
            color: form.ink
            font.pixelSize: 15
            font.weight: Font.Medium
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: form.gutter
        spacing: form.gap
        RowLayout {
            spacing: 8
            LabelText {
                Layout.fillWidth: true
                text: "Syncthia"
                font.pixelSize: 23
                font.weight: Font.DemiBold
                color: form.ink
            }
            Rectangle {
                width: 8; height: width; radius: width / 2
                color: Sync.Daemon.armed ? form.accent : form.muted
            }
            LabelText {
                text: Sync.Daemon.armed ? "Daemon running" : "Daemon stopped"
                color: Sync.Daemon.armed ? form.accent : form.muted
            }
        }
        LabelText { text: "MIDI Clock   /   24 PPQN"; font.pixelSize: 12 }
        Item { Layout.preferredHeight: 4 }
        RowLayout {
            spacing: form.gap
            LabelText { text: "MIDI output"; Layout.preferredWidth: form.captionWidth }
            ComboBox {
                id: destination
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                implicitHeight: form.rowHeight
                model: Sync.Daemon.ports
                currentIndex: Sync.Daemon.ids.indexOf(form.draftId)
                displayText: currentIndex < 0 ? (count ? "Choose output" : "No outputs") : currentText
                onActivated: index => form.draftId = Sync.Daemon.ids[index]
                Accessible.name: "MIDI output"
                leftPadding: 10
                rightPadding: 26
                palette.window: form.field
                palette.base: form.field
                palette.text: form.ink
                palette.buttonText: form.ink
                palette.highlight: "#345850"
                palette.highlightedText: form.ink
                contentItem: LabelText {
                    color: form.ink
                    text: destination.displayText
                    elide: Text.ElideMiddle
                }
                indicator: LabelText {
                    x: destination.width - width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "▾"
                }
                background: Rectangle {
                    radius: 6
                    color: form.field
                    border.color: destination.visualFocus ? form.accent : form.edge
                }
                ToolTip.visible: hovered && currentIndex >= 0
                ToolTip.text: currentText
                ToolTip.delay: 700
            }
            ActionButton { text: "Refresh"; onClicked: Sync.Daemon.refresh() }
        }
        RowLayout {
            spacing: form.gap
            LabelText { text: "Clock delay"; Layout.preferredWidth: form.captionWidth }
            TextField {
                id: offset
                Layout.preferredWidth: 76
                implicitHeight: form.rowHeight
                text: Number(Sync.Daemon.delayTenths / 10).toLocaleString(Qt.locale(), "f", 1)
                Accessible.name: "Clock delay in milliseconds"
                font.pixelSize: 14
                color: acceptableInput ? form.ink : form.amber
                horizontalAlignment: Text.AlignRight
                rightPadding: 10
                selectByMouse: true
                onActiveFocusChanged: if (activeFocus) selectAll()
                validator: DoubleValidator {
                    bottom: 0; top: 250; decimals: 1
                    notation: DoubleValidator.StandardNotation
                    locale: Qt.locale().name
                }
                background: Rectangle {
                    radius: 6
                    color: form.field
                    border.color: offset.activeFocus ? form.accent : form.edge
                }
            }
            LabelText { text: "ms" }
            Item { Layout.fillWidth: true }
            LabelText { text: "0–250 ms"; font.pixelSize: 12 }
        }
        Item { Layout.preferredHeight: 4 }
        Rectangle { color: "#38424f"; Layout.fillWidth: true; implicitHeight: 1 }
        Item { Layout.preferredHeight: 2 }
        RowLayout {
            Layout.fillWidth: true
            Readout { label: "Transport"; reading: Sync.Daemon.transportText }
            Readout { label: "Project BPM"; reading: Sync.Daemon.bpm > 0 ? String(Sync.Daemon.bpm) : "—" }
            Readout { label: "Clock output"; reading: Sync.Daemon.outputText }
        }
        Item { Layout.preferredHeight: 4 }
        RowLayout {
            spacing: form.gap
            ActionButton {
                text: "Start"; Layout.fillWidth: true
                enabled: !Sync.Daemon.armed && form.canStart
                onClicked: Sync.Daemon.start()
            }
            ActionButton {
                text: "Stop"; Layout.fillWidth: true
                enabled: Sync.Daemon.armed
                onClicked: Sync.Daemon.stop()
            }
            ActionButton {
                text: "Restart"; Layout.fillWidth: true
                enabled: Sync.Daemon.armed && form.canStart
                onClicked: Sync.Daemon.restart()
            }
        }
        LabelText {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 36
            font.pixelSize: 12
            wrapMode: Text.Wrap
            maximumLineCount: 2
            text: !offset.acceptableInput ? "Enter 0 to 250 ms with up to one decimal place."
                : form.changed && Sync.Daemon.busy ? "Stop transport and wait for MIDI Stop to apply changes."
                : Sync.Daemon.problem || (form.changed ? "Apply changes before starting or restarting."
                : !form.valid ? "Choose a MIDI output, then click Apply."
                : Sync.Daemon.armed ? "The clock daemon stays running when you close this window."
                : "Start the daemon before pressing Play or Record.")
            color: Sync.Daemon.problem || !offset.acceptableInput ? form.amber : form.muted
        }
        RowLayout {
            spacing: form.gap
            Item { Layout.fillWidth: true }
            ActionButton {
                text: "OK"; primary: true
                enabled: form.valid && (!form.changed || form.canApply)
                onClicked: if (form.save()) form.dismiss()
            }
            ActionButton { text: "Cancel"; onClicked: form.dismiss() }
            ActionButton { text: "Apply"; enabled: form.canApply; onClicked: form.save() }
        }
    }
}
