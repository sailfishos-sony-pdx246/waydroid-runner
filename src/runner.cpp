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

#include "runner.h"
#include "androidstate.h"
#include "appwindows.h"
#include "setup.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QProcessEnvironment>
#include <QSettings>
#include <QUrl>
#include <QStandardPaths>
#include <QTimer>

#include <MDConfItem>

#include <iostream>

#include <unistd.h>
#include <csignal>
#include <sys/prctl.h>

#include <QDebug>

#ifndef WAYDROID_PATH
#define WAYDROID_PATH "/usr/bin/waydroid"
#endif

// Waydroid's root service (container manager)
static QDBusMessage containerCall(const QString &method)
{
  QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("id.waydro.Container"),
                                                     QStringLiteral("/ContainerManager"),
                                                     QStringLiteral("id.waydro.ContainerManager"),
                                                     method);
  call.setAutoStartService(false);
  return call;
}

// The Android session goes with the runner: when the runner ends without
// stopping it (the compositor restarted, a crash), the session gets
// SIGTERM, on which it stops Android, instead of staying without its
// display and keeping a new runner from starting one
namespace {
class SessionProcess : public QProcess
{
public:
  explicit SessionProcess(QObject *parent) : QProcess(parent) {}

protected:
  void setupChildProcess() override
  {
    prctl(PR_SET_PDEATHSIG, SIGTERM);
  }
};
}

Runner::Runner(QString nestedSocket, QString hostSocket, QObject *parent):
  QObject(parent),
  m_nested_socket(nestedSocket),
  m_host_socket(hostSocket),
  m_wayland_socket(nestedSocket)
{
  m_status = tr("Initializing");
  m_status_code = Status::Idle;
  // Wayland: the runner's window until start() decides
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert("WAYLAND_DISPLAY", m_wayland_socket);

  // prepare processes
  m_process_session = new SessionProcess(this);
  m_process_session->setProcessEnvironment(env);

  connect(m_process_session, &QProcess::errorOccurred, this, &Runner::onError);
  connect(m_process_session, &QProcess::readyReadStandardError, this, &Runner::onStdErr);
  connect(m_process_session, &QProcess::readyReadStandardOutput, this, &Runner::onStdOut);
  connect(m_process_session, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, &Runner::onFinished);
  connect(m_process_session,&QProcess::started, this, &Runner::onCheckSession);

  m_process_fullui = new QProcess(this);
  m_process_fullui->setProcessEnvironment(env);

  connect(m_process_fullui, &QProcess::readyReadStandardError, this, &Runner::onStdErr);
  connect(m_process_fullui, &QProcess::readyReadStandardOutput, this, &Runner::onStdOut);
  connect(m_process_fullui, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, &Runner::onFullUIFinished);

  // "waydroid session stop" in a process of its own: m_process_session may
  // be the running session
  m_process_stop = new QProcess(this);

  connect(m_process_stop, &QProcess::readyReadStandardError, this, &Runner::onStdErr);
  connect(m_process_stop, &QProcess::readyReadStandardOutput, this, &Runner::onStdOut);
  connect(m_process_stop, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, &Runner::onStopFinished);

  // "waydroid prop get sys.boot_completed" while Android starts
  m_process_boot = new QProcess(this);
  m_process_boot->setProcessEnvironment(env);
  connect(m_process_boot, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, [this]() {
            const QByteArray value = m_process_boot->readAllStandardOutput().trimmed();
            m_process_boot->readAllStandardError();
            if (value.endsWith("1"))
              setAndroidReady();
            else
              QTimer::singleShot(2000, this, &Runner::checkBooted);
          });

  // "waydroid prop get waydroid.alien_windows" once Android has booted with
  // per-app windows
  m_process_alien = new QProcess(this);
  m_process_alien->setProcessEnvironment(env);
  connect(m_process_alien, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, [this]() {
            const QByteArray value = m_process_alien->readAllStandardOutput().trimmed();
            m_process_alien->readAllStandardError();
            if (value.endsWith("1") || !m_app_windows || !sessionActive() ||
                m_status_code == Status::StoppingSession)
              return;
            std::cerr << "Android's display driver made no window per app: "
                         "starting Android again in the runner's window" << std::endl;
            m_app_windows_failed = true;
            m_restart_in_window = true;
            stopSession();
          });

  // "waydroid app launch", one at a time
  m_process_launch = new QProcess(this);
  m_process_launch->setProcessEnvironment(env);

  connect(m_process_launch, &QProcess::readyReadStandardError, this, &Runner::onStdErr);
  connect(m_process_launch, &QProcess::readyReadStandardOutput, this, &Runner::onStdOut);
  // It returns once Android has started and opened the app
  connect(m_process_launch, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
          this, [this]() { emit appLaunched(); launchPendingApp(); });
}

Runner::~Runner()
{
  std::cout << "Closing Android session" << std::endl;
  if (m_process_session && m_process_session->state() == QProcess::Running)
    {
      QProcess::execute(WAYDROID_PATH, QStringList() << "session" << "stop");
      m_process_session->waitForFinished(3000);
    }

  if (m_process_fullui)
    {
      if (m_process_fullui->state() == QProcess::Running)
        m_process_fullui->waitForFinished(3000);
    }
}

void Runner::start()
{
  if (sessionActive())
    return;

  // shouldn't happen
  if (!m_process_session)
    {
      m_status = tr("Session process not available, cannot start");
      m_status_code = Status::ErrorSessionNotAvailable;
      emit statusChanged();
      return;
    }

  // Without Android's images a session cannot start: the window offers the
  // setup first, which calls start() again when it is done
  if (!Setup::initialized())
    {
      m_status = tr("Android is not set up yet");
      m_status_code = Status::NotSetUp;
      emit statusChanged();
      return;
    }

  // Its images are being replaced: the update starts Android when it is done
  if (m_updating)
    {
      setUpdating(true);
      return;
    }

  // Android left without its session is being stopped: start afterwards
  if (m_orphan_stop)
    {
      m_start_after_stop = true;
      return;
    }

  QMap<QString, QString> session = containerSession();
  if (!session.isEmpty())
    {
      // Android still runs for a session of ours that is gone (it crashed,
      // or was killed together with this app): stop it, then start
      if (isOrphaned(session))
        {
          stopOrphaned(true);
          return;
        }

      m_status = tr("Android runs in another Waydroid session. Stop that session to start Android here.");
      m_status_code = Status::ErrorSessionRunning;
      emit statusChanged();
      return;
    }

  m_orphaned = false;
  m_ui_ready = false;
  m_android_ready = false;

  // Android's display (appwindows.h): lipstick's own with a window per app
  // when the user's setting asks for them and Android's display driver can
  // make them, else the runner's window. Waydroid's display driver makes
  // them when lipstick offers alien_manager, with Android in its phone mode.
  m_app_windows = false;
  if (!m_app_windows_failed)
    {
      if (MDConfItem(appWindowsKey).value(true).toBool())
        m_app_windows = appWindowsAvailable();
      else
        std::cerr << "Per-app windows: off (Settings > Apps > Waydroid)\n";
    }
  setWaylandDisplay(m_app_windows ? m_host_socket : m_nested_socket);
  std::cerr << (m_app_windows ? "Per-app windows on " : "Android in the runner's window, on ")
            << m_wayland_socket.toStdString() << std::endl;

  m_process_session->start(WAYDROID_PATH, QStringList() << "session" << "start");
  m_status = tr("Starting Android session");
  m_status_code = Status::StartingSession;
  emit statusChanged();
}

void Runner::stopSession()
{
  // no session process: Waydroid's own stop would signal the gone session's
  // process ID (stopOrphaned)
  if (!sessionActive() && (m_orphaned || m_orphan_stop))
    {
      stopOrphaned(false);
      return;
    }

  if (m_process_stop->state() != QProcess::NotRunning)
    return;

  m_process_stop->start(WAYDROID_PATH, QStringList() << "session" << "stop");
  m_ui_ready = false;
  m_status = tr("Stopping Android session");
  m_status_code = Status::StoppingSession;
  emit statusChanged();
}

void Runner::setUpdating(bool updating)
{
  m_updating = updating;
  // A session that still runs or stops keeps its status until it ends
  if (updating && !sessionActive() && !m_orphaned && !m_orphan_stop)
    {
      if (m_status_code != Status::Updating)
        {
          m_status = tr("Updating Android");
          m_status_code = Status::Updating;
          emit statusChanged();
        }
    }
  else if (!updating && m_status_code == Status::Updating)
    {
      m_status = tr("Android session finished");
      m_status_code = Status::Idle;
      emit statusChanged();
    }
}

void Runner::launchApp(const QString &package)
{
  m_pending_app = package;
  m_last_app = package;
  launchPendingApp();
}

void Runner::launchPendingApp()
{
  // Only into our running session: without one, "waydroid app launch" would
  // start a session of its own
  if (m_pending_app.isEmpty() || !m_ui_ready || m_status_code != Status::WaitingForUI ||
      m_process_launch->state() != QProcess::NotRunning)
    return;

  m_process_launch->start(WAYDROID_PATH, QStringList() << "app" << "launch" << m_pending_app);
  m_pending_app.clear();
}

void Runner::removeApp(const QString &package)
{
  if (!m_pending_removals.contains(package) && package != m_removing_app)
    m_pending_removals << package;
  removePendingApps();
}

bool Runner::removingApps() const
{
  return !m_pending_removals.isEmpty() || !m_removing_app.isEmpty();
}

void Runner::removePendingApps()
{
  // As launchPendingApp: only into our running session
  if (m_pending_removals.isEmpty() || !m_ui_ready || m_status_code != Status::WaitingForUI ||
      !m_removing_app.isEmpty())
    return;

  m_removing_app = m_pending_removals.takeFirst();
  std::cout << "Uninstalling " << m_removing_app.toStdString() << std::endl;
  // It replies once Android has removed the app, which may take a while for
  // an app with much data (the root service gives up after 2 minutes)
  QDBusMessage call = containerCall(QStringLiteral("UninstallApp"));
  call << m_removing_app;
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 150 * 1000), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
      QDBusPendingReply<> reply = *w;
      w->deleteLater();
      const QString package = m_removing_app;
      m_removing_app.clear();
      QString error;
      if (reply.isError())
        {
          error = reply.error().message();
          std::cerr << "Not uninstalled: " << package.toStdString() << ": " << error.toStdString() << std::endl;
        }
      else
        std::cout << "Uninstalled " << package.toStdString() << std::endl;
      emit appRemoved(package, error);
      removePendingApps();
    });
}

// Waydroid's launcher for an Android app (user_manager): its Name, or the
// package without a launcher, and its Icon
static void readLauncher(const QString &package, QString *name, QString *icon)
{
  *name = package;
  icon->clear();
  QString desktop = QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                                           QStringLiteral("waydroid.%1.desktop").arg(package));
  if (desktop.isEmpty())
    return;
  QSettings entry(desktop, QSettings::IniFormat);
  entry.setIniCodec("UTF-8");
  entry.beginGroup(QStringLiteral("Desktop Entry"));
  *name = entry.value(QStringLiteral("Name"), package).toString();
  *icon = entry.value(QStringLiteral("Icon")).toString();
}

QString Runner::appName(const QString &package) const
{
  QString name, icon;
  readLauncher(package, &name, &icon);
  return name;
}

void Runner::setStartingApp(const QString &package)
{
  QString name, icon;
  readLauncher(package, &name, &icon);
  if (!icon.isEmpty() && icon.startsWith(QLatin1Char('/')))
    icon = QUrl::fromLocalFile(icon).toString();
  else
    icon.clear();
  m_starting_app_name = name;
  m_starting_app_icon = icon;
  emit startingAppChanged();
}

void Runner::clearStartingApp()
{
  if (m_starting_app_name.isEmpty())
    return;
  m_starting_app_name.clear();
  m_starting_app_icon.clear();
  emit startingAppChanged();
}

bool Runner::sessionActive() const
{
  return m_process_session && m_process_session->state() != QProcess::NotRunning;
}

void Runner::checkStatus()
{
  QProcess check;
  m_status_container_running = false;
  m_status_session_running = false;
  m_status_wayland_socket = QString();

  check.start(WAYDROID_PATH, QStringList() << "status");
  check.waitForFinished();
  auto stdout = check.readAllStandardOutput().split('\n');
  QString wd = QStringLiteral("Wayland display:");
  for (QString line: stdout)
    {
      if (line.indexOf("Container:") >= 0 && line.indexOf("RUNNING") > 0)
        m_status_container_running = true;
      if (line.indexOf("Session:") >= 0 && line.indexOf("RUNNING") > 0)
        m_status_session_running = true;
      int wdi = line.indexOf(wd);
      if (wdi >= 0)
        m_status_wayland_socket = line.mid(wdi + wd.length()).trimmed();
    }
}

void Runner::onCheckSession()
{
  // check if session is running
  checkStatus();
  if (m_status_session_running && m_status_container_running)
    {
      qDebug() << "Current Wayland socket: " << m_status_wayland_socket;
      if (m_wayland_socket != m_status_wayland_socket)
        {
          std::cerr << "Android session running using Wayland display: " << m_status_wayland_socket.toStdString() << "\n"
                    << "Expected value: " << m_wayland_socket.toStdString() << std::endl;
          m_status = tr("Unexpected Wayland display setting for running Android session. Stopping the execution.");
          m_status_code = Status::ErrorUnexpected;
          emit statusChanged();
          return;
        }

      if (m_app_windows)
        {
          // Each app opens in a window of its own: no full UI to wait for,
          // but Android has to have booted. Until then the starting screen
          // shows (Service::Launch); "waydroid app launch" would also wait,
          // without telling the user anything.
          if (!m_android_ready)
            {
              if (m_status_code != Status::StartingSession)
                {
                  m_status = tr("Starting Android session");
                  m_status_code = Status::StartingSession;
                  emit statusChanged();
                }
              QTimer::singleShot(2000, this, &Runner::checkBooted);
              return;
            }
          m_ui_ready = true;
          m_google_apps = AndroidState::withGoogleApps(AndroidState::readConfig());
          m_status = tr("Android is running");
          m_status_code = Status::WaitingForUI;
          emit statusChanged();
          launchPendingApp();
          removePendingApps();
          return;
        }

      // this called only once as timer single shots will not be requested
      m_process_fullui->start(WAYDROID_PATH, QStringList() << "show-full-ui");
      m_status = tr("Waiting for Android UI");
      m_status_code = Status::WaitingForUI;
      emit statusChanged();
    }
  else if (sessionActive())
    QTimer::singleShot(2000, this, &Runner::onCheckSession);
}

void Runner::setAndroidReady()
{
  if (m_android_ready)
    return;
  m_android_ready = true;
  std::cout << "Android has booted" << std::endl;
  if (m_app_windows)
    checkAppWindows();
  if (m_app_windows && m_status_code == Status::StartingSession && sessionActive())
    onCheckSession();
}

// The same through Android's property, should the session's message not
// come (it is Waydroid's log text)
void Runner::checkBooted()
{
  if (m_android_ready || !sessionActive() || m_status_code != Status::StartingSession)
    return;
  if (m_process_boot->state() != QProcess::NotRunning)
    return;
  m_process_boot->start(WAYDROID_PATH, QStringList() << "prop" << "get" << "sys.boot_completed");
}

void Runner::checkAppWindows()
{
  // The display driver sets it when it uses lipstick's alien_manager, early
  // in Android's start. It is not there with Android's own display driver
  // (an overlay that is not mounted), or with persist.waydroid.alien_windows
  // set to false in Android itself.
  if (m_process_alien->state() == QProcess::NotRunning)
    m_process_alien->start(WAYDROID_PATH, QStringList() << "prop" << "get" << "waydroid.alien_windows");
}

void Runner::setWaylandDisplay(const QString &socket)
{
  m_wayland_socket = socket;
  for (QProcess *process : {m_process_session, m_process_fullui, m_process_launch, m_process_boot, m_process_alien})
    {
      QProcessEnvironment env = process->processEnvironment();
      env.insert("WAYLAND_DISPLAY", socket);
      process->setProcessEnvironment(env);
    }
}

void Runner::onError(QProcess::ProcessError /*error*/)
{
  std::cerr << m_process_session->errorString().toStdString() << "\n";
}

void Runner::onFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
  onStdErr();
  onStdOut();

  const bool stopAsked = (m_status_code == Status::StoppingSession);

  m_ui_ready = false;
  m_android_ready = false;
  m_pending_app.clear();
  m_pending_removals.clear();

  bool c = (exitStatus == QProcess::CrashExit);
  if (m_crashed != c)
    {
      m_crashed = c;
      emit crashedChanged(m_crashed);
    }

  if (m_exit_code != exitCode)
    {
      m_exit_code = exitCode;
      emit exitCodeChanged(m_exit_code);
    }

  // A session that ends as it should stops Android first. One that crashed
  // (or was killed) leaves Android running: orphaned. Its record stays with
  // the root service even if the container has stopped too; it has to go
  // before a new session can start.
  const QMap<QString, QString> session = containerSession();
  m_orphaned = isOrphaned(session);
  const bool androidRuns = m_orphaned && session.value(QStringLiteral("state")) != QLatin1String("STOPPED");

  // a stop was asked for, and the session crashed on the way: finish it
  // (onOrphanedStopped reports the end)
  if (stopAsked && m_orphaned)
    {
      stopOrphaned(false);
      return;
    }

  // Android's display driver made no window per app (checkAppWindows):
  // Android starts again, in the runner's window, with the last app
  if (m_restart_in_window)
    {
      m_restart_in_window = false;
      if (stopAsked && !m_orphaned && !c && !exitCode)
        {
          start();
          if (!m_last_app.isEmpty())
            launchApp(m_last_app);
          emit windowNeeded();
          return;
        }
    }

  const QString orphanedText = tr("Android still runs, but its notifications, clipboard and app launchers do not work until it restarts.");

  if (m_crashed) {
    m_status = androidRuns ? tr("Waydroid's session crashed.") + " " + orphanedText
                           : tr("Android session crashed");
    m_status_code = Status::ErrorCrashed;
  } else if (m_exit_code) {
    m_status = androidRuns ? tr("Waydroid's session ended with the exit code %1.").arg(m_exit_code) + " " + orphanedText
                           : tr("Android session finished with the exit code %1").arg(m_exit_code);
    m_status_code = Status::ErrorExited;
  } else if (androidRuns) {
    m_status = tr("Waydroid's session ended.") + " " + orphanedText;
    m_status_code = Status::ErrorExited;
  } else if (m_orphaned) {
    m_status = tr("Android session finished");
    m_status_code = Status::ErrorExited;
  } else {
    m_status = tr("Android session finished");
    m_status_code = Status::Idle;
  }
  emit statusChanged();
  emit exit();
}

QMap<QString, QString> Runner::containerSession() const
{
  QMap<QString, QString> session;
  QDBusMessage reply = QDBusConnection::systemBus().call(containerCall(QStringLiteral("GetSession")),
                                                         QDBus::Block, 5000);
  if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
    {
      std::cerr << "No session from Waydroid's service: " << reply.errorMessage().toStdString() << "\n";
      return session;
    }

  // a{ss}
  const QVariant v = reply.arguments().first();
  if (v.userType() == qMetaTypeId<QDBusArgument>())
    v.value<QDBusArgument>() >> session;
  else
    {
      const QVariantMap map = v.toMap();
      for (auto i = map.constBegin(); i != map.constEnd(); ++i)
        session.insert(i.key(), i.value().toString());
    }
  return session;
}

bool Runner::isOrphaned(const QMap<QString, QString> &session) const
{
  if (session.isEmpty() || session.value(QStringLiteral("user_id")) != QString::number(getuid()) ||
      sessionActive())
    return false;

  // The recorded session process ("waydroid session start"): still running,
  // e.g. started in a terminal? Gone, or its ID taken by another process.
  bool ok = false;
  const uint pid = session.value(QStringLiteral("pid")).toUInt(&ok);
  if (!ok || pid == 0)
    return true;
  QFile cmdline(QStringLiteral("/proc/%1/cmdline").arg(pid));
  if (!cmdline.open(QIODevice::ReadOnly))
    return true;
  const QList<QByteArray> args = cmdline.readAll().split('\0');
  bool waydroid = false;
  for (const QByteArray &a: args)
    if (a == "waydroid" || a.endsWith("/waydroid"))
      waydroid = true;
  return !(waydroid && args.contains("session") && args.contains("start"));
}

void Runner::stopOrphaned(bool startAfterwards)
{
  m_start_after_stop = startAfterwards;
  if (m_orphan_stop)
    return;

  // An app asked for meanwhile (launcher, notification) opens after a restart
  m_orphan_stop = true;
  m_orphaned = false;
  m_ui_ready = false;

  QDBusMessage call = containerCall(QStringLiteral("Stop"));
  // quit_session: no SIGUSR1 to the recorded process ID
  call << false;
  // the root service stops the container before it answers
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 60000), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, &Runner::onOrphanedStopped);

  std::cerr << "Stopping Android, which still runs without its session\n";
  m_status = tr("Stopping Android");
  m_status_code = Status::StoppingSession;
  emit statusChanged();
}

void Runner::onOrphanedStopped(QDBusPendingCallWatcher *watcher)
{
  watcher->deleteLater();
  m_orphan_stop = false;
  if (watcher->isError())
    std::cerr << "Waydroid's service did not stop Android: " << watcher->error().message().toStdString() << "\n";

  // Stopped: the root service has dropped the session
  const bool stopped = !isOrphaned(containerSession());
  const bool startNow = stopped && m_start_after_stop;
  m_start_after_stop = false;
  if (startNow)
    {
      start();
      return;
    }

  // Not stopped: no new attempt by itself (the window offers one)
  m_pending_app.clear();
  m_pending_removals.clear();
  m_orphaned = !stopped;
  if (stopped) {
    m_status = tr("Android session finished");
    m_status_code = Status::Idle;
  } else {
    m_status = tr("Android still runs without its session and could not be stopped.");
    m_status_code = Status::ErrorUnexpected;
  }
  emit statusChanged();
  emit exit();
}

void Runner::onStopFinished()
{
  onStdErr();
  onStdOut();

  // The end of our own session is reported by onFinished. Otherwise this
  // was a session started elsewhere (ErrorSessionRunning): a start is
  // possible again.
  if (!sessionActive() && m_status_code == Status::StoppingSession)
    {
      m_status = tr("Android session finished");
      m_status_code = Status::Idle;
      emit statusChanged();
    }
}

void Runner::onFullUIFinished()
{
  onStdErr();
  onStdOut();

  // show-full-ui has reached Android's platform service: apps can be opened
  if (m_status_code == Status::WaitingForUI)
    {
      m_ui_ready = true;
      launchPendingApp();
      removePendingApps();
    }
}

static QByteArray output(bool err, const char *prefix, QProcess *process)
{
  if (!process || !process->isReadable())
    return QByteArray();

  QByteArray txt = err ? process->readAllStandardError() : process->readAllStandardOutput();
  if (!txt.isEmpty())
    {
      if (err)
        std::cerr << prefix << " " << txt.constData() << std::flush;
      else
        std::cout << prefix << " " << txt.constData() << std::flush;
    }
  return txt;
}

void Runner::onStdErr()
{
  if (m_process_session)
    output(true, "[Session]", m_process_session);
  if (m_process_fullui)
    output(true, "[FullUI]", m_process_fullui);
  if (m_process_stop)
    output(true, "[Stop]", m_process_stop);
  if (m_process_launch)
    output(true, "[Launch]", m_process_launch);
}

void Runner::onStdOut()
{
  if (m_process_session)
    {
      // Waydroid's user manager, once Android has booted and unlocked
      const QByteArray txt = output(false, "[Session]", m_process_session);
      if (txt.contains("Android with user") && txt.contains("is ready"))
        setAndroidReady();
    }
  if (m_process_fullui)
    output(false, "[FullUI]", m_process_fullui);
  if (m_process_stop)
    output(false, "[Stop]", m_process_stop);
  if (m_process_launch)
    output(false, "[Launch]", m_process_launch);
}
