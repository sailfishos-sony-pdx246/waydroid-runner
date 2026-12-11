/****************************************************************************
**
** Copyright (C) 2026 Johannes Meyer zum Alten Borgloh
**
** This file is part of Waydroid Runner.
**
** You may use this file under the terms of the BSD license as follows:
**
** "Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions are
** met:
**   * Redistributions of source code must retain the above copyright
**     notice, this list of conditions and the following disclaimer.
**   * Redistributions in binary form must reproduce the above copyright
**     notice, this list of conditions and the following disclaimer in
**     the documentation and/or other materials provided with the
**     distribution.
**   * Neither the name of the copyright holder nor the names of its
**     contributors may be used to endorse or promote products derived
**     from this software without specific prior written permission.
**
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
** "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
** LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
** A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
** OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
** OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."
**
**
****************************************************************************/

import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Configuration 1.0
import com.jolla.settings 1.0
import org.sailfishosopen.waydroidrunner 1.0

// Settings > Apps > Waydroid. The running instance follows a change of
// "Closing the window" at once (Service::closeActionKey); "A window for each
// app" applies at Android's next start (src/appwindows.h). Android can be
// updated and removed here
// (Android, the package's QML plugin): Waydroid's packages are part of the
// image. The page asks the download channel for an update whenever it
// opens; the Waydroid app runs the update. With Google apps, the page shows
// the ID for Google Play's registration. The Android section also tells
// where Android's storage is (~/android_storage). Installed apps lists the
// Android apps that the user installed, to uninstall them: Sailfish OS's home
// screen cannot.
ApplicationSettings {
    id: page

    readonly property string registrationPage: "https://www.google.com/android/uncertified"

    function gigabytes(bytes) {
        return (bytes / 1e9).toLocaleString(Qt.locale(), 'f', 1)
    }

    // "42 MB" or "1.3 GB"
    function size(bytes) {
        return bytes >= 1e9 ? qsTr("%1 GB").arg(gigabytes(bytes))
                            : qsTr("%1 MB").arg(Math.max(1, Math.round(bytes / 1e6)))
    }

    // a build time in seconds since 1970
    function buildDate(seconds) {
        return Format.formatDate(new Date(seconds * 1000), Formatter.DateLong)
    }

    // userAppsModel follows android.userApps row by row: the rows that stay
    // keep their items, and with them a remorse that runs on one
    function syncUserApps() {
        var apps = android.userApps
        var listed = {}
        var i, j
        for (i = 0; i < apps.length; ++i)
            listed[apps[i].packageName] = true
        for (j = userAppsModel.count - 1; j >= 0; --j) {
            if (!listed[userAppsModel.get(j).packageName])
                userAppsModel.remove(j)
        }
        for (i = 0; i < apps.length; ++i) {
            var app = {"packageName": apps[i].packageName, "name": apps[i].name, "icon": apps[i].icon}
            for (j = i; j < userAppsModel.count; ++j) {
                if (userAppsModel.get(j).packageName === app.packageName)
                    break
            }
            if (j === userAppsModel.count) {
                userAppsModel.insert(i, app)
            } else {
                if (j !== i)
                    userAppsModel.move(j, i, 1)
                userAppsModel.set(i, app)
            }
        }
    }

    onStatusChanged: {
        if (status === PageStatus.Activating) {
            android.refresh()
            if (android.setUp)
                android.checkForUpdate()
            if (android.setUp && android.googleApps)
                android.readGoogleServicesId()
            if (android.setUp)
                android.readUserApps()
        }
    }

    Android {
        id: android

        onUserAppsChanged: page.syncUserApps()
    }

    // Apps installed or uninstalled in Android while Settings was in the
    // background: the list is read again when it comes back on this page
    Connections {
        target: Qt.application
        onActiveChanged: {
            if (Qt.application.active && page.status === PageStatus.Active && android.setUp)
                android.readUserApps()
        }
    }

    ListModel {
        id: userAppsModel
    }

    ConfigurationValue {
        id: appWindows
        key: "/apps/waydroid-runner/app_windows"
        defaultValue: true
    }

    // A window for each Android app, or all of Android in the Waydroid
    // window. Not shown where this phone has no display driver for them or
    // lipstick does not offer them; disabled while they cannot be used.
    TextSwitch {
        readonly property bool usable: android.appWindowsUnavailable.length === 0
        readonly property bool androidRuns: android.runnerState === "running"
                                            || android.runnerState === "starting"

        visible: android.setUp && android.appWindowsSupported && android.state !== Android.Removing
        enabled: usable
        automaticCheck: false
        checked: usable && appWindows.value
        text: qsTr("A window for each app")
        description: {
            if (!usable)
                return android.appWindowsUnavailable
            var text = checked
                    ? qsTr("Every Android app opens in a window of its own, with its own cover in the app switcher.")
                    : qsTr("All of Android runs in the Waydroid window, with Android's home screen.")
            if (androidRuns && android.runnerAppWindows !== checked)
                text += " " + qsTr("This applies when Android starts again.")
            return text
        }
        onClicked: appWindows.value = !appWindows.value
    }

    ConfigurationValue {
        id: closeAction
        key: "/apps/waydroid-runner/close_action"
        defaultValue: "keep-running"
    }

    ComboBox {
        label: qsTr("Closing the window")
        currentIndex: closeAction.value === "stop" ? 1 : 0
        description: currentIndex === 1
                     ? qsTr("Stops Android. Opening the window starts it again, which takes about 15 seconds. No notifications while it is stopped.")
                     : qsTr("Android keeps running in the background: its apps can show notifications, and the window opens again at once.")

        menu: ContextMenu {
            MenuItem {
                text: qsTr("Keeps Android running")
                onClicked: closeAction.value = "keep-running"
            }
            MenuItem {
                text: qsTr("Stops Android")
                onClicked: closeAction.value = "stop"
            }
        }
    }

    SectionHeader {
        text: qsTr("Android")
    }

    Column {
        width: parent.width
        spacing: Theme.paddingLarge

        readonly property bool removing: android.state === Android.Removing

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            color: Theme.highlightColor
            text: {
                if (parent.removing)
                    return qsTr("Removing Android")
                if (android.setUp && android.googleApps)
                    return qsTr("Android with Google apps is set up. Its images take %1 GB, its apps and their data come on top.")
                           .arg(page.gigabytes(android.bytesUsed))
                if (android.setUp)
                    return qsTr("Android is set up. Its images take %1 GB, its apps and their data come on top.")
                           .arg(page.gigabytes(android.bytesUsed))
                if (android.bytesUsed > 0)
                    return qsTr("An unfinished setup of Android left %1 GB of files.")
                           .arg(page.gigabytes(android.bytesUsed))
                if (android.state === Android.Removed)
                    return qsTr("Android has been removed. Waydroid offers to set it up again when you open it.")
                return qsTr("Android is not set up. Waydroid offers to set it up when you open it.")
            }
        }

        // ~/android_storage: the port's Waydroid mounts Android's storage
        // there (waydroid-android-storage@.service at login, and at
        // Android's first start)
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            visible: android.setUp && !parent.removing
            text: qsTr("Android's storage is the folder android_storage in your home folder: Gallery shows its pictures under Android™ storage. Files you copy there appear in Android's Files app at once, and in Android's galleries when you switch to Android.")
        }

        // Android's own settings: with a window per app there is no Android
        // home screen to open them from
        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: android.setUp && !parent.removing
            text: qsTr("Android settings")
            onClicked: android.openAndroidSettings()
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            visible: android.setUp && !parent.removing
            text: qsTr("Android's Settings app: permissions, notifications and storage of Android's apps, and uninstalling them.")
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !parent.removing && (android.runnerState === "running" || android.runnerState === "starting")
            text: qsTr("Stop Android")
            onClicked: android.stopAndroid()
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            visible: !parent.removing && (android.runnerState === "running" || android.runnerState === "starting")
            text: qsTr("Android runs and closes its apps when it stops. Opening an Android app starts it again; until then its apps show no notifications.")
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            color: Theme.errorColor
            visible: android.state === Android.Failed
            text: android.error
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryHighlightColor
            visible: android.state === Android.Failed && android.errorDetail.length > 0
            text: android.errorDetail
        }

        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            size: BusyIndicatorSize.Medium
            running: parent.removing
            visible: running
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !parent.removing && (android.setUp || android.bytesUsed > 0)
            text: qsTr("Remove Android")
            onClicked: pageStack.push(removeDialog)
        }
    }

    // Updates: the download channel that Android was set up from may offer a
    // newer build. Waydroid then downloads only what is newer, unpacks it
    // over the old images and keeps Android's data.
    SectionHeader {
        visible: updates.visible
        text: qsTr("Updates")
    }

    Column {
        id: updates

        width: parent.width
        spacing: Theme.paddingLarge
        visible: android.setUp && android.state !== Android.Removing
                 && android.updateState !== Android.Unknown

        readonly property bool available: android.updateState === Android.Available
        readonly property bool enoughSpace: android.bytesFree < 0 || android.bytesFree >= android.updateBytesNeeded

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            color: Theme.highlightColor
            text: {
                switch (android.updateState) {
                case Android.Checking:
                    return qsTr("Looking for an update of Android")
                case Android.UpToDate:
                    return android.installedBuild > 0
                           ? qsTr("Android is up to date: its build of %1.").arg(page.buildDate(android.installedBuild))
                           : qsTr("Android is up to date.")
                case Android.Available:
                    return android.updateBuild > 0
                           ? qsTr("An update of Android is available: its build of %1, %2 to download.")
                             .arg(page.buildDate(android.updateBuild)).arg(page.size(android.updateBytes))
                           : qsTr("An update of Android is available: %1 to download.")
                             .arg(page.size(android.updateBytes))
                case Android.CheckFailed:
                    return qsTr("Could not look for an update of Android.")
                }
                return ""
            }
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            visible: updates.available
            text: qsTr("Android's apps, their data and the files in android_storage stay. Android stops during the update and starts again afterwards.")
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            color: Theme.errorColor
            visible: updates.available && !updates.enoughSpace
            text: qsTr("Only %1 GB are free; the update needs about %2 GB. Free some space first.")
                  .arg(page.gigabytes(android.bytesFree)).arg(page.gigabytes(android.updateBytesNeeded))
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: android.updateState === Android.CheckFailed ? Theme.secondaryHighlightColor : Theme.errorColor
            visible: android.updateError.length > 0
            text: android.updateError
        }

        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            size: BusyIndicatorSize.Medium
            running: android.updateState === Android.Checking
            visible: running
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: updates.available
            enabled: updates.enoughSpace
            text: qsTr("Update Android")
            onClicked: pageStack.push(updateDialog)
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: android.updateState === Android.CheckFailed
            text: qsTr("Look again")
            onClicked: android.checkForUpdate()
        }
    }

    // Google Play lets an uncertified device sign in once its ID is
    // registered with Google
    SectionHeader {
        visible: googlePlay.visible
        text: qsTr("Google Play")
    }

    Column {
        id: googlePlay

        width: parent.width
        spacing: Theme.paddingLarge
        visible: android.setUp && android.googleApps && android.state !== Android.Removing

        readonly property bool hasId: android.googleServicesId.length > 0

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            color: Theme.highlightColor
            text: qsTr("Google sees Waydroid as an uncertified device. Before you sign in to Google Play, register this device once: open Google's registration page, sign in there with your Google account and enter the ID below. Then stop Android on the Waydroid app's cover and open Waydroid again.")
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.fontSizeLarge
            color: Theme.primaryColor
            visible: googlePlay.hasId
            text: android.googleServicesId
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: android.googleServicesIdError.length > 0 ? Theme.errorColor : Theme.secondaryHighlightColor
            visible: !googlePlay.hasId && !android.readingGoogleServicesId
            text: android.googleServicesIdError.length > 0
                  ? android.googleServicesIdError
                  : qsTr("The ID appears here once Android has started with a network connection. This takes a minute after its first start.")
        }

        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            size: BusyIndicatorSize.Medium
            running: android.readingGoogleServicesId
            visible: running
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: googlePlay.hasId
            text: qsTr("Copy the ID")
            onClicked: Clipboard.text = android.googleServicesId
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !googlePlay.hasId && !android.readingGoogleServicesId
            text: qsTr("Look again")
            onClicked: android.readGoogleServicesId()
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Open the registration page")
            onClicked: Qt.openUrlExternally(page.registrationPage)
        }
    }

    // The Android apps that the user installed (not Android's own, which
    // cannot be uninstalled), to uninstall them
    SectionHeader {
        visible: installedApps.visible
        text: qsTr("Installed apps")
    }

    Column {
        id: installedApps

        width: parent.width
        visible: android.setUp && android.state !== Android.Removing && userAppsModel.count > 0

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            text: qsTr("The Android apps that you installed. Tap one to uninstall it. If Android does not run, it starts for this and stops again afterwards.")
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2*x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.errorColor
            visible: android.uninstallError.length > 0
            text: android.uninstallError
        }

        Item {
            width: 1
            height: Theme.paddingMedium
        }

        Repeater {
            model: userAppsModel

            ListItem {
                id: appItem

                readonly property bool uninstalling: android.uninstalling.indexOf(model.packageName) >= 0

                function uninstall() {
                    var packageName = model.packageName
                    remorseAction(qsTr("Uninstalling"), function() { android.uninstallApp(packageName) })
                }

                width: installedApps.width
                contentHeight: Theme.itemSizeMedium
                enabled: !uninstalling
                onClicked: openMenu()

                menu: Component {
                    ContextMenu {
                        MenuItem {
                            text: qsTr("Uninstall")
                            onClicked: appItem.uninstall()
                        }
                    }
                }

                Image {
                    id: appIcon

                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.iconSizeMedium
                    height: Theme.iconSizeMedium
                    sourceSize.width: width
                    sourceSize.height: height
                    source: model.icon.length > 0
                            ? model.icon
                            : "image://theme/icon-m-file-apk?" + (appItem.highlighted ? Theme.highlightColor : Theme.primaryColor)
                    opacity: appItem.uninstalling ? Theme.opacityLow : 1.0
                }

                Column {
                    anchors {
                        left: appIcon.right
                        leftMargin: Theme.paddingMedium
                        right: busy.visible ? busy.left : parent.right
                        rightMargin: Theme.horizontalPageMargin
                        verticalCenter: parent.verticalCenter
                    }

                    Label {
                        width: parent.width
                        truncationMode: TruncationMode.Fade
                        color: appItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        opacity: appItem.uninstalling ? Theme.opacityLow : 1.0
                        text: model.name
                    }

                    Label {
                        width: parent.width
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: appItem.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                        text: !appItem.uninstalling
                              ? model.packageName
                              : android.runnerState === "running"
                                ? qsTr("Uninstalling")
                                : qsTr("Starting Android to uninstall it")
                    }
                }

                BusyIndicator {
                    id: busy

                    anchors {
                        right: parent.right
                        rightMargin: Theme.horizontalPageMargin
                        verticalCenter: parent.verticalCenter
                    }
                    size: BusyIndicatorSize.ExtraSmall
                    running: appItem.uninstalling
                    visible: running
                }
            }
        }
    }

    Component {
        id: updateDialog

        Dialog {
            onAccepted: android.update()

            Column {
                width: parent.width
                spacing: Theme.paddingLarge

                DialogHeader {
                    acceptText: qsTr("Update")
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeExtraLarge
                    color: Theme.highlightColor
                    text: qsTr("Update Android?")
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    color: Theme.highlightColor
                    text: qsTr("The Waydroid app opens and stops Android, which closes Android's apps. It downloads %1, checks and unpacks it, and starts Android again. This takes a few minutes; use Wi-Fi if your mobile data is limited.")
                          .arg(page.size(android.updateBytes))
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.secondaryHighlightColor
                    text: qsTr("Android's apps, their data and the files in android_storage stay.")
                }
            }
        }
    }

    Component {
        id: removeDialog

        Dialog {
            onAccepted: android.remove()

            Column {
                width: parent.width
                spacing: Theme.paddingLarge

                DialogHeader {
                    acceptText: qsTr("Remove")
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeExtraLarge
                    color: Theme.highlightColor
                    text: qsTr("Remove Android?")
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    color: Theme.highlightColor
                    text: qsTr("Android stops, and Android itself, its apps, their data and the files in android_storage are deleted from this phone. This cannot be undone.")
                }

                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2*x
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.secondaryHighlightColor
                    text: qsTr("Waydroid can set Android up again afterwards, with or without Google apps. That downloads about 1 GB, or 1.4 GB with Google apps.")
                }
            }
        }
    }
}
