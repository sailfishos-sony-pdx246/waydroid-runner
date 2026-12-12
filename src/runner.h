/****************************************************************************
**
** Copyright (C) 2020 Rinigus https://github.com/rinigus
**
** This file is part of Flatpak Runner.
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

#ifndef RUNNER_H
#define RUNNER_H

#include <QMap>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

class QDBusPendingCallWatcher;

class Runner : public QObject
{
  Q_OBJECT

  Q_PROPERTY(bool crashed READ crashed NOTIFY crashedChanged)
  Q_PROPERTY(int  exitCode READ exitCode NOTIFY exitCodeChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(Status statusCode READ statusCode NOTIFY statusChanged)
  Q_PROPERTY(bool orphaned READ orphaned NOTIFY statusChanged)
  Q_PROPERTY(bool updating READ updating NOTIFY statusChanged)
  // The app being opened while Android starts (per-app windows): the
  // window shows its starting screen
  Q_PROPERTY(QString startingAppName READ startingAppName NOTIFY startingAppChanged)
  Q_PROPERTY(QString startingAppIcon READ startingAppIcon NOTIFY startingAppChanged)
  // Android runs with a window per app (since its last start): the runner's
  // window then shows where Android's apps are instead of Android
  Q_PROPERTY(bool appWindows READ appWindows NOTIFY statusChanged)
  // Android's system image has Google apps (Google Play); read when Android
  // is up with a window per app
  Q_PROPERTY(bool googleApps READ googleApps NOTIFY statusChanged)

public:
  enum class Status
  {
    ErrorExited = -5,
    ErrorCrashed = -4,
    ErrorUnexpected = -3,
    ErrorSessionRunning = -2,
    ErrorSessionNotAvailable = -1,
    Idle = 0,
    StartingSession = 1,
    WaitingForUI= 2,
    StoppingSession = 3,
    // Waydroid is not set up yet: the window offers the setup (Setup)
    NotSetUp = 4,
    // Android is being updated (setUpdating): the window shows the update
    Updating = 5,
  };
  Q_ENUM(Status);

  // Android's display: nestedSocket, the runner's compositor (all of Android
  // in its window), or hostSocket, the session's compositor with a window
  // per app (appwindows.h). Each start() decides.
  Runner(QString nestedSocket, QString hostSocket, QObject *parent=nullptr);
  virtual ~Runner();

  // Starts Android. Android that still runs without its session (orphaned)
  // is stopped first: a restart.
  Q_INVOKABLE void start();
  Q_INVOKABLE void stopSession();

  // While Android is updated (Service::Update), its images are replaced:
  // start() does nothing. Without a session the status is Updating.
  Q_INVOKABLE void setUpdating(bool updating);
  bool updating() const { return m_updating; }

  // Open an Android app: in a window of its own, or in the full UI. Before
  // Android is up, the last requested app waits for it.
  Q_INVOKABLE void launchApp(const QString &package);

  // Uninstall an Android app through Waydroid's root service
  // (id.waydro.ContainerManager.UninstallApp, a patch of this port's
  // Waydroid: Android's own "pm uninstall" in the container; "waydroid app
  // remove" cannot uninstall an app from a store). Waydroid's session then
  // deletes the app's launcher. Before Android is up, the request waits for
  // it; a session that ends drops it. One at a time, in order.
  Q_INVOKABLE void removeApp(const QString &package);
  // removals that wait for Android, or run
  bool removingApps() const;

  // Android runs with a window per app (since its last start)
  bool appWindows() const { return m_app_windows; }
  bool googleApps() const { return m_google_apps; }

  // An Android app's name in the app grid (Waydroid's launcher for it), or
  // the package if it has no launcher
  Q_INVOKABLE QString appName(const QString &package) const;

  // The starting screen's app: name and icon from its launcher
  void setStartingApp(const QString &package);
  void clearStartingApp();
  QString startingAppName() const { return m_starting_app_name; }
  QString startingAppIcon() const { return m_starting_app_icon; }

  // the session process runs (starting, running or stopping Android)
  bool sessionActive() const;
  // Android's UI is up in our session: its apps can be opened
  bool uiReady() const { return m_ui_ready && m_status_code == Status::WaitingForUI; }

  // Android runs without its session: a session of this user ended (a crash)
  // and left it running, without the session's links to Sailfish OS
  // (notifications, clipboard, launchers of new apps, opening apps). The
  // window offers a restart; start() and stopSession() stop it first.
  bool orphaned() const { return m_orphaned; }
  // that Android is being stopped (stopOrphaned)
  bool stoppingOrphaned() const { return m_orphan_stop; }

  bool crashed() const { return m_crashed; }
  int  exitCode() const { return m_exit_code; }
  QString status() const { return m_status; }
  Status statusCode() const { return m_status_code; }

signals:
  void crashedChanged(bool crashed);
  void exitCodeChanged(int exitCode);
  void statusChanged();
  void startingAppChanged();
  // "waydroid app launch" has returned: Android has started and opened the
  // app (its window comes next)
  void appLaunched();
  // Android has uninstalled package; or not, and error tells why
  void appRemoved(const QString &package, const QString &error);
  // Android starts again in the runner's window (checkAppWindows): show it
  void windowNeeded();

  void exit();

protected:
  void checkStatus();

  // The session that Waydroid's root service tracks (GetSession): user_id,
  // pid, state (the container's), ...; empty if none or no answer
  QMap<QString, QString> containerSession() const;
  // that session is of this user, and neither our session process nor the
  // recorded one runs
  bool isOrphaned(const QMap<QString, QString> &session) const;
  // Stops orphaned Android through the root service: Stop(false), which does
  // not signal the session's recorded process ID (by now it may belong to
  // another process, which SIGUSR1 would end). Then start() if asked.
  void stopOrphaned(bool startAfterwards);
  void onOrphanedStopped(QDBusPendingCallWatcher *watcher);

protected:
  void onError(QProcess::ProcessError error);
  void onFinished(int /*exitCode*/, QProcess::ExitStatus exitStatus);
  void onStopFinished();
  void onFullUIFinished();
  void onCheckSession();
  // Android has booted (the session's "Android with user 0 is ready", or
  // sys.boot_completed): apps can be opened, the starting screen can go
  void setAndroidReady();
  void checkBooted();
  // With per-app windows: that Android's display driver made them
  // (waydroid.alien_windows). If not, Android starts again in the window.
  void checkAppWindows();
  void setWaylandDisplay(const QString &socket);
  void onStdOut();
  void onStdErr();
  void launchPendingApp();
  void removePendingApps();

protected:
  QProcess   *m_process_session{nullptr};
  QProcess   *m_process_fullui{nullptr};
  QProcess   *m_process_stop{nullptr};
  QProcess   *m_process_launch{nullptr};
  QProcess   *m_process_boot{nullptr};
  QProcess   *m_process_alien{nullptr};
  QString     m_nested_socket;
  QString     m_host_socket;
  // the display of the session (m_nested_socket or m_host_socket)
  QString     m_wayland_socket;
  bool        m_app_windows{false};
  bool        m_google_apps{false};
  // Android's display driver made no windows per app: the runner's window
  // from now on, and the start that found it out is redone there
  bool        m_app_windows_failed{false};
  bool        m_restart_in_window{false};
  QString     m_last_app;
  QString     m_pending_app;
  QStringList m_pending_removals;
  // the package whose removal runs
  QString     m_removing_app;
  QString     m_starting_app_name;
  QString     m_starting_app_icon;
  // Apps can be launched: the session runs (per-app windows), or
  // show-full-ui has finished and Android's platform service answers
  bool        m_ui_ready{false};
  // Android has booted in our session. The container and the session are
  // RUNNING within a second of "session start", long before that.
  bool        m_android_ready{false};

  QString     m_status;
  Status      m_status_code = Status::Idle;
  bool        m_status_session_running{false};
  bool        m_status_container_running{false};
  QString     m_status_wayland_socket;
  bool        m_crashed{false};
  int         m_exit_code{0};
  bool        m_orphaned{false};
  // Stop(false) under way; start() once it is done
  bool        m_orphan_stop{false};
  bool        m_start_after_stop{false};
  bool        m_updating{false};

};

#endif // RUNNER_H
