import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property Oran7MusicPlaylistView playlist
    property string cardObjectName
    property string blurObjectName
    property string loginObjectName
    property url iconSource
    property Component iconGlyph
    property color accentColor
    property string title
    property string hint
    property string loginText
    property bool showLogin: false
    property alias loginGradientStart: loginButton.gradientStart
    property alias loginGradientEnd: loginButton.gradientEnd
    property color loginTextColor: "white"
    readonly property bool blurRequested: emptyCard.visible
    readonly property font uiFont: typeof Oran7UiPreferences !== "undefined"
        ? Oran7UiPreferences.font : Qt.application.font

    signal loginRequested()

    anchors.top: playlist.top
    anchors.topMargin: 82
    anchors.bottom: playlist.bottom
    anchors.left: playlist.left
    anchors.right: playlist.right
    anchors.leftMargin: 33
    anchors.rightMargin: 16
    Item {
        id: emptyCard
        objectName: root.cardObjectName
        readonly property real availableHeight: Math.max(0, parent.height - 24)
        readonly property real cornerRadius: 18
        anchors.centerIn: parent
        width: Math.max(0, Math.min(340, parent.width - 24))
        height: Math.min(availableHeight, Math.max(width * 0.6, emptyContent.implicitHeight + 32))
        visible: width > 0 && height > 0
        opacity: 0
        clip: true

        onVisibleChanged: {
            if (visible) {
                fadeIn.restart()
            } else {
                fadeIn.stop()
                opacity = 0
            }
        }
        Component.onCompleted: if (visible && !fadeIn.running) fadeIn.start()

        NumberAnimation {
            id: fadeIn
            target: emptyCard
            property: "opacity"
            from: 0
            to: 1
            duration: 240
            easing.type: Easing.OutCubic
        }

        Loader {
            id: emptyBlur
            objectName: root.blurObjectName
            anchors.fill: parent
            active: emptyCard.visible && playlist.backdropBlurTexture !== null
            sourceComponent: Oran7PlaylistBlurSlice {
                source: playlist.backdropBlurTexture
                sourcePosition: playlist.backdropPosition(emptyCard)
                radius: emptyCard.cornerRadius
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: emptyCard.cornerRadius
            color: playlist.playlistSurface
            opacity: emptyBlur.item ? playlist.playlistBlurTintOpacity : 1
            border.color: Qt.alpha(playlist.playlistBackgroundInk, 0.22)
        }

        ColumnLayout {
            id: emptyContent
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 32)
            spacing: 10
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 54
                Layout.preferredHeight: 54
                radius: 15
                color: Qt.alpha(root.accentColor, 0.10)
                border.color: Qt.alpha(root.accentColor, 0.22)
                Loader {
                    anchors.centerIn: parent
                    width: 34; height: 34
                    sourceComponent: root.iconGlyph ?? imageIcon
                    Component {
                        id: imageIcon
                        Image {
                            source: root.iconSource
                            sourceSize: Qt.size(34, 34)
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: root.title
                font.family: root.uiFont.family
                font.pixelSize: 16
                font.bold: true
                color: playlist.playlistText
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: root.hint
                visible: text.length > 0
                color: playlist.playlistSecondaryText
                font.family: root.uiFont.family
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            Oran7LoginAction {
                id: loginButton
                objectName: root.loginObjectName
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.max(114, implicitWidth)
                Layout.topMargin: 4
                visible: root.showLogin
                text: root.loginText
                palette.buttonText: root.loginTextColor
                onClicked: root.loginRequested()
            }
        }
    }
}
