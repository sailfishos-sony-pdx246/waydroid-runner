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

#ifndef SERVICE_H
#define SERVICE_H

#include <QDBusContext>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

class MDConfItem;
class QQuickView;
class QTimer;
class Runner;
class Setup;

// D-Bus interface of the running instance. The launchers (X-Maemo-Method:
// the Waydroid icon and the Android apps' icons), a tap on an Android
// notification (Lipstick's remote action), a second start of the program and
// scripts reach the instance through it.
// Closing the window keeps Android running, unless the setting closeActionKey
// (Settings > Apps > Waydroid) is "stop"; the instance quits once the session
// has ended and the window is closed. While Android is being set up (Setup),
// closing the window lets the setup finish; the instance quits after it.
//
// "Open" is not QWindow's visibility: Lipstick hides the main window of an
// application with a cover whenever it is not on screen (in the app switcher,
// display off). The window is closed only by a close event (Lipstick's
// close, Hide()) and open again once it is shown.
//
// Whenever the window comes to the front while Android runs, Waydroid's root
// service is asked to have Android scan its storage (onApplicationStateChanged).
//
// If Waydroid's session crashes, Android keeps running without it
// (Runner::orphaned). The open window offers a restart; closing it stops that
// Android. With the window closed, Android is restarted once by itself (it ran
// in the background for its notifications); after a second crash within 5
// minutes it is stopped.
//
// Update() updates Android (Settings > Apps > Waydroid, when its download
// channel offers newer images): it stops Android, runs the update in the
// window (Setup::startUpdate) and starts Android again when it is done.
// Started through D-Bus activation for it, the instance does not start
// Android first (main.cpp).
//
// Uninstall() uninstalls an Android app (Settings > Apps > Waydroid lists the
// apps that the user installed; Sailfish OS's home screen cannot uninstall
// them). If Android does not run, it starts for this without a window, and
// stops again once the app is gone (checkRemovals), unless the window or an
// app was opened meanwhile.
class Service : public QObject, protected QDBusContext
{
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.sailfishosopen.WaydroidRunner")

  Q_PROPERTY(QString State READ state)
  Q_PROPERTY(bool Open READ open)
  // Android runs (or starts) with a window per app: decided at its start,
  // before State becomes "starting". The settings page compares it with
  // the setting, which applies at the next start.
  Q_PROPERTY(bool AppWindows READ appWindows)

public:
  static const QString name;
  static const QString path;
  // dconf key: what closing the window does, "keep-running" (also when
  // unset) or "stop"
  static const QString closeActionKey;

  Service(QQuickView *view, Runner *runner, Setup *setup, QObject *parent=nullptr);

  QString state() const;
  bool open() const { return m_open; }
  bool appWindows() const;
  // a method was called through D-Bus (main.cpp: an instance started
  // through D-Bus activation leaves the start of Android to that call)
  bool called() const { return m_called; }

  // Ask the instance that owns the D-Bus name to show its window
  static bool activateInstance();

  // From the window's page while Android runs with a window per app
  // (MainPage): open one of Android's apps in its own window, and close the
  // runner's window once that window has come over it, as the starting
  // screen does (onActiveChanged)
  Q_INVOKABLE void openApp(const QString &package);

public slots:
  // Launcher entry point. The Waydroid icon calls it without arguments:
  // Show(). An Android app's launcher passes the app's package first
  // (X-Maemo-Fixed-Args): Launch(package).
  Q_SCRIPTABLE void activateWindow(const QStringList &args);
  // Open an Android app: in a window of its own (per-app windows), or in
  // the runner's window, and show it
  Q_SCRIPTABLE void Launch(const QString &package);
  // Show the window; starts Android if it does not run. With a window per
  // app and Android running it does nothing: a notification's tap, whose
  // target Android opens in the app's own window.
  Q_SCRIPTABLE void Show();
  // As if the user closed the window: Android keeps running, unless the
  // setting is "stop"
  Q_SCRIPTABLE void Hide();
  Q_SCRIPTABLE void Stop();
  // Stop Android, update it, start it again; the window shows the update
  Q_SCRIPTABLE void Update();
  // Uninstall an Android app (Runner::removeApp), starting Android for it
  // if needed. Replies once Android has uninstalled it. Errors: InvalidArgs
  // (no package name), and org.sailfishosopen.WaydroidRunner.Error.NotSetUp,
  // .Updating, .Orphaned (Android runs without its session: the window
  // offers a restart), .Stopped (Android stopped first) or .Failed (with
  // Android's reason).
  Q_SCRIPTABLE void Uninstall(const QString &package);

private slots:
  // The starting screen closes once the app's window is over it
  void onActiveChanged();
  // ... two seconds later (onActiveChanged)
  void closeStartingScreen();

signals:
  Q_SCRIPTABLE void StateChanged(const QString &state);
  Q_SCRIPTABLE void OpenChanged(bool open);

protected:
  bool eventFilter(QObject *object, QEvent *event) override;
  // show the window, without starting Android
  void showWindow();
  // Start Android if needed, and show the window
  void openWindow();
  // Android does not run: the update itself
  void startUpdate();
  void onStatusChanged();
  void onSessionFinished();
  void onCloseActionChanged();
  bool stopOnClose() const;
  void onSetupStateChanged();
  void onSetupFinished();
  void onApplicationStateChanged(Qt::ApplicationState state);
  void onAppRemoved(const QString &package, const QString &error);
  // Stops Android once the apps are gone, if it started for their removal
  void checkRemovals();

protected:
  QQuickView *m_view;
  Runner     *m_runner;
  Setup      *m_setup;
  MDConfItem *m_close_action;
  QString     m_state;
  bool        m_open{false};
  bool        m_called{false};
  // since the last restart by itself (onSessionFinished)
  QElapsedTimer m_restarted;
  // Showing an app's starting screen while Android starts (Launch)
  bool        m_starting{false};
  bool        m_starting_launched{false};
  bool        m_closing_starting_screen{false};
  QTimer     *m_close_starting_timer{nullptr};
  // Uninstall: the apps on their way out, and whether Android started for
  // them alone (it is stopped again afterwards)
  struct Removal
  {
    // the app had a launcher when its removal was asked for
    bool launcher{false};
    // since Android uninstalled it; invalid before
    QElapsedTimer done;
  };
  QMap<QString, Removal> m_removals;
  // the D-Bus calls that wait for their app's removal
  QList<QPair<QString, QDBusMessage>> m_uninstall_calls;
  QTimer     *m_removal_timer{nullptr};
  bool        m_stop_after_removal{false};
};

#endif // SERVICE_H
