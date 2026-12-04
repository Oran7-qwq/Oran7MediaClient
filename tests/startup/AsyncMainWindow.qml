import QtQuick
import QtQuick.Window

Window {
    id: root
    objectName: "__Oran7Window__"
    width: 640
    height: 420
    visible: false
    property bool restored: false
    property bool runtimeRequested: false
    readonly property bool runtimeReady: runtimePage.status === Loader.Ready
    readonly property bool startupPageReady: page.status === Loader.Ready
    Rectangle { anchors.fill: parent; color: "#171a22" }
    Loader {
        id: page
        anchors.fill: parent
        active: root.restored && Oran7Startup.preparingMain
        asynchronous: true
        sourceComponent: Item {
            Repeater {
                model: 100
                Rectangle { width: 2; height: 2; x: index * 2; color: "#8090a0" }
            }
        }
    }
    Loader {
        id: runtimePage
        active: root.runtimeRequested
        asynchronous: true
        sourceComponent: Item {}
    }
}
