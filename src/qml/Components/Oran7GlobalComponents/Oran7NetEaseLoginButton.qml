import QtQuick
import Oran7NetEaseAuth 1.0

Oran7MusicAccountButton {
    accountIcon: "qrc:/image/thesvg_netease-cloud-music.png"
    tintIcon: true
    brandColor: "#fc3d49"
    loggedIn: NcmSession.isLoggedIn
    userName: NcmSession.userName
    nicknameObjectName: "neteaseAccountNickname"
}
