import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings window page: cache and log files of the application, their size, and removing
// them by hand. Each removal asks first and says what follows from it; it is done at once,
// not by the window's OK. Projects, recordings and settings are never touched here.
SettingsPage {
    id: root

    required property StorageModel storage

    function load() {
        root.storage.refresh()
    }

    pageId: "storage"
    title: qsTr("Cache and Logs")

    SettingsGroup {
        title: qsTr("Cache")
        keywords: qsTr("powerpoint fonts disk space clear")
        filter: root.filter
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.storage.hasCache
                  ? qsTr("Converted PowerPoint presentations and the free fonts downloaded for them: <b>%1</b> in %n file(s).", "", root.storage.cacheFiles)
                        .arg(root.storage.cacheSize)
                  : qsTr("This build keeps no cache.")
            textFormat: Text.StyledText
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
        }
        Text {
            Layout.fillWidth: true
            visible: root.storage.hasCache
            wrapMode: Text.WordWrap
            text: qsTr("After clearing: a PowerPoint input is converted again the next time it is opened "
                       + "(a few seconds to a minute), and its fonts are downloaded again (needs internet). "
                       + "Presentations on screen now stay as they are.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontSmall
        }
        FlatButton {
            Layout.alignment: Qt.AlignLeft
            visible: root.storage.hasCache
            implicitHeight: 28
            text: qsTr("Clear Cache…")
            enabled: root.storage.cacheFiles > 0
            onClicked: confirmCache.open()
        }
    }

    SettingsGroup {
        title: qsTr("Application log")
        keywords: qsTr("logs files diagnostics delete")
        filter: root.filter
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("%n log file(s), <b>%1</b>. The 20 newest are kept; older ones are deleted when the application starts.", "", root.storage.logFiles)
                      .arg(root.storage.logsSize)
            textFormat: Text.StyledText
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("The logs record what happened during each session. They help find the cause of a "
                       + "problem after a show: keep the log of a show that went wrong until it is looked at.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontSmall
        }
        RowLayout {
            spacing: Theme.spacing
            FlatButton {
                implicitHeight: 28
                text: qsTr("Open Logs Folder")
                onClicked: root.storage.openLogsFolder()
            }
            FlatButton {
                implicitHeight: 28
                text: qsTr("Delete Old Logs…")
                enabled: root.storage.oldLogFiles > 0
                onClicked: confirmLogs.open()
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Projects, recordings, snapshots, settings and stream keys are never removed here.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontSmall
        }
    }

    FlatDialog {
        id: confirmCache
        title: qsTr("Clear Cache")
        modal: true
        width: 420
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Ok | Dialog.Cancel
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Clear")
        onAccepted: root.storage.clearCache()

        Text {
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: qsTr("Remove %1 of converted presentations and downloaded fonts? PowerPoint inputs "
                       + "are converted again when they are next opened.").arg(root.storage.cacheSize)
            color: Theme.textPrimary
            font.pixelSize: Theme.fontNormal
        }
    }

    FlatDialog {
        id: confirmLogs
        title: qsTr("Delete Old Logs")
        modal: true
        width: 420
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Ok | Dialog.Cancel
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Delete")
        onAccepted: root.storage.deleteOldLogs()

        Text {
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: qsTr("Delete %n log file(s) of earlier sessions? What they recorded cannot be looked at "
                       + "afterwards. The log of this session is kept.", "", root.storage.oldLogFiles)
            color: Theme.textPrimary
            font.pixelSize: Theme.fontNormal
        }
    }
}
