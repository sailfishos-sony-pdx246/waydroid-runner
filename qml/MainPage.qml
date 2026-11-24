/****************************************************************************
**
** Copyright (C) 2017-2020 Elros https://github.com/elros34
**               2020-2021 Rinigus https://github.com/rinigus
**               2012 Digia Plc and/or its subsidiary(-ies).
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
import "."
import org.sailfishosopen 1.0

Page {
    id: root
    objectName: "mainPage"

    property bool appFinished: false
    property bool appStarted: false
    property int  nwindows: 0
    property bool settingsInitDone: false
    // Android is not set up yet, or is being updated: the setup or the
    // update instead of the session's status
    property bool setupShown: runner.statusCode == Runner.NotSetUp
                              || runner.statusCode == Runner.Updating
    // The session ended with an error, or Android still runs without it
    property bool restartShown: runner.orphaned || runner.statusCode == Runner.ErrorCrashed
                                || runner.statusCode == Runner.ErrorExited

    SetupView {
        anchors.fill: parent
        visible: root.setupShown
    }

    BusyIndicator {
        id: busyInd
        anchors.centerIn: root
        running: false
        size: BusyIndicatorSize.Large
        visible: !root.setupShown
    }

    // The app being opened while Android starts (per-app windows)
    property bool startingApp: runner.startingAppName !== ""

    // Start and end notification
    Image {
        anchors.centerIn: busyInd
        source: root.startingApp && runner.startingAppIcon !== ""
                ? runner.startingAppIcon : Qt.resolvedUrl("icons/waydroid.png")
        sourceSize.width: root.startingApp ? Theme.iconSizeLauncher : busyInd.width / 2
        sourceSize.height: root.startingApp ? Theme.iconSizeLauncher : busyInd.width / 2
        visible: (!appStarted || appFinished) && !root.setupShown
    }

    Label {
        id: hintLabel
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: busyInd.bottom
        anchors.topMargin: Theme.paddingLarge
        font.pixelSize: Theme.fontSizeLarge
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: root.startingApp ? runner.startingAppName : runner.status
        visible: (!appStarted || appFinished) && !root.setupShown && !root.restartShown
        width: root.width - 2*Theme.horizontalPageMargin
        wrapMode: Text.WordWrap
    }

    // After a crash Android's display may still be there and cover the page:
    // this sits on top of it (WindowContainer's z is 1)
    Rectangle {
        id: restartBanner
        z: 2
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: restartColumn.height + 2*Theme.paddingLarge
        color: Theme.rgba(Theme.highlightDimmerColor, 0.9)
        visible: root.restartShown

        // touches on the banner do not reach Android
        MouseArea {
            anchors.fill: parent
        }

        Column {
            id: restartColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: Theme.horizontalPageMargin
            anchors.rightMargin: Theme.horizontalPageMargin
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.paddingLarge

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: runner.status
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: runner.orphaned ? qsTr("Restart Android") : qsTr("Start Android")
                onClicked: {
                    runner.start();
                    busyInd.running = true;
                }
            }
        }
    }

    Label {
        id: startingLabel
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: hintLabel.bottom
        anchors.topMargin: Theme.paddingSmall
        color: Theme.secondaryHighlightColor
        horizontalAlignment: Text.AlignHCenter
        // The session may run already while Android still boots
        text: qsTr("Starting Android")
        visible: root.startingApp && !root.setupShown
        width: root.width - 2*Theme.horizontalPageMargin
        wrapMode: Text.WordWrap
    }

    Button {
        anchors.top: hintLabel.bottom
        anchors.topMargin: Theme.paddingLarge
        anchors.horizontalCenter: parent.horizontalCenter
        text: runner.statusCode == Runner.Idle ? qsTr("Start Waydroid Session") : qsTr("Stop Waydroid Session")
        visible: (runner.statusCode == Runner.ErrorSessionRunning || runner.statusCode == Runner.ErrorUnexpected || runner.statusCode == Runner.Idle)
                 && !root.restartShown

        onClicked: {
            if (runner.statusCode == Runner.ErrorSessionRunning || runner.statusCode == Runner.ErrorUnexpected) {
                runner.stopSession();
            } else if (runner.statusCode == Runner.Idle) {
                runner.start();
                busyInd.running = true;
            } else {
                console.log("Unexpected code", runner.statusCode);
            }
        }
    }

    // Connections and signal handlers
    Connections {
        target: runner
        onExit: {
            appFinished = true;
            busyInd.running = false;
        }
        onStartingAppChanged: {
            if (root.startingApp)
                busyInd.running = true;
        }
        onStatusChanged: {
            console.log("Status: ", runner.statusCode, runner.status);
            if (runner.statusCode == Runner.StartingSession) {
                // started again after the session ended: the status shows
                // until Android's display is back (onNwindowsChanged)
                appFinished = false;
                appStarted = false;
                busyInd.running = true;
            }
        }
    }

    Component.onCompleted: {
        busyInd.running = true;
    }

    onNwindowsChanged: {
        if (nwindows > 0) {
            appStarted = true;
            busyInd.running = false;
        }
    }

    // Handling of contained application
    function windowAdded(window) {
        var windowContainerComponent = Qt.createComponent("WindowContainer.qml");
        if (windowContainerComponent.status !== Component.Ready) {
            console.warn("Error loading WindowContainer.qml: " +  windowContainerComponent.errorString());
            return;
        }

        var windowContainer = windowContainerComponent.createObject(root, {
                                                                        child: compositor.item(window),
                                                                        popup: nwindows > 0
                                                                    });

//        console.log("New window: " + windowContainer.child + " " +
//                    windowContainer.child.width + " x " + windowContainer.child.height + " / " +
//                    windowContainer.child.x + " , " + windowContainer.child.y)

        nwindows += 1;
    }

    function windowResized(window) {
        window.width = window.surface.size.width;
        window.height = window.surface.size.height;
    }

    function removeWindow(window) {
        window.destroy();
        nwindows -= 1;
//        console.log("Window destroyed")
    }
}

