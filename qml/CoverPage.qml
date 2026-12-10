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
import org.sailfishosopen 1.0

// Shown in the app switcher. Closing the window keeps Android running, so
// the cover offers stopping it.
CoverBackground {
    id: cover

    property bool sessionUp: runner.statusCode == Runner.StartingSession
                             || runner.statusCode == Runner.WaitingForUI

    // Android is being updated (runner.statusCode Updating)
    function updateText() {
        if (setup.state == Setup.Running)
            return setup.progress < 0 ? qsTr("Updating Android")
                                      : qsTr("Updating Android, %1 %").arg(Math.round(100 * setup.progress))
        if (setup.state == Setup.Failed)
            return qsTr("Updating Android failed")
        if (setup.state == Setup.Cancelled)
            return qsTr("The update was cancelled")
        return runner.status
    }

    Image {
        id: icon
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.verticalCenter
        source: Qt.resolvedUrl("icons/waydroid.png")
        sourceSize.width: parent.width / 2
        opacity: cover.sessionUp ? 1.0 : Theme.opacityLow
    }

    Label {
        anchors.top: icon.bottom
        anchors.topMargin: Theme.paddingMedium
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width - 2*Theme.paddingMedium
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        maximumLineCount: 3
        truncationMode: TruncationMode.Fade
        font.pixelSize: Theme.fontSizeSmall
        text: runner.statusCode == Runner.WaitingForUI
              ? qsTr("Android is running")
              : (runner.orphaned
                 ? qsTr("Android needs a restart")
                 : (runner.statusCode == Runner.Updating
                    ? cover.updateText()
                    : (runner.statusCode == Runner.NotSetUp && setup.state == Setup.Running
                       ? (setup.progress < 0 ? qsTr("Setting up Android")
                                             : qsTr("Setting up Android, %1 %").arg(Math.round(100 * setup.progress)))
                       : runner.status)))
    }

    CoverActionList {
        enabled: cover.sessionUp

        CoverAction {
            iconSource: "image://theme/icon-cover-cancel"
            onTriggered: runner.stopSession()
        }
    }

    // Android still runs without its session (a crash): restart or stop it
    CoverActionList {
        enabled: runner.orphaned

        CoverAction {
            iconSource: "image://theme/icon-cover-refresh"
            onTriggered: runner.start()
        }

        CoverAction {
            iconSource: "image://theme/icon-cover-cancel"
            onTriggered: runner.stopSession()
        }
    }
}
