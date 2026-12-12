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

#include "service.h"
#include "runner.h"
#include "setup.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QEvent>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>

#include <MDConfItem>

#include <iostream>

const QString Service::name = QStringLiteral("org.sailfishosopen.WaydroidRunner");
const QString Service::path = QStringLiteral("/org/sailfishosopen/WaydroidRunner");
const QString Service::closeActionKey = QStringLiteral("/apps/waydroid-runner/close_action");

namespace {

// An Android package name, as Android's package manager takes it
const QRegularExpression packageName(QStringLiteral("^[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z][A-Za-z0-9_]*)+$"));

const QString errorPrefix = QStringLiteral("org.sailfishosopen.WaydroidRunner.Error.");

// Android started for uninstalling apps stops again once Waydroid's session
// has deleted their launchers, and Android has had the time to write its
// package list (about 10 seconds after a change): Waydroid's stop kills
// Android (lxc-stop -k). After a minute in any case.
const qint64 removalSettleTime = 12 * 1000;
const qint64 removalMaxTime = 60 * 1000;

// Waydroid's launcher of an Android app (user_manager); empty without one
QString launcherOf(const QString &package)
{
  return QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                                QStringLiteral("waydroid.%1.desktop").arg(package));
}

}

Service::Service(QQuickView *view, Runner *runner, Setup *setup, QObject *parent):
  QObject(parent),
  m_view(view),
  m_runner(runner),
  m_setup(setup)
{
  m_state = state();
  connect(m_runner, &Runner::statusChanged, this, &Service::onStatusChanged);
  connect(m_runner, &Runner::exit, this, &Service::onSessionFinished);
  connect(m_setup, &Setup::stateChanged, this, &Service::onSetupStateChanged);
  connect(m_setup, &Setup::finished, this, &Service::onSetupFinished);
  m_view->installEventFilter(this);

  connect(m_runner, &Runner::appLaunched, this, [this]() {
      m_starting_launched = true;
      onActiveChanged();
  });
  connect(m_runner, &Runner::windowNeeded, this, &Service::Show);
  connect(m_runner, &Runner::appRemoved, this, &Service::onAppRemoved);

  m_removal_timer = new QTimer(this);
  m_removal_timer->setInterval(1000);
  connect(m_removal_timer, &QTimer::timeout, this, &Service::checkRemovals);
  m_close_starting_timer = new QTimer(this);
  m_close_starting_timer->setSingleShot(true);
  m_close_starting_timer->setInterval(2000);
  connect(m_close_starting_timer, &QTimer::timeout, this, &Service::closeStartingScreen);
  connect(m_view, &QWindow::activeChanged, this, &Service::onActiveChanged);

  m_close_action = new MDConfItem(closeActionKey, this);
  connect(m_close_action, &MDConfItem::valueChanged, this, &Service::onCloseActionChanged);

  connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &Service::onApplicationStateChanged);
}

QString Service::state() const
{
  switch (m_runner->statusCode())
    {
    case Runner::Status::Idle:
      return QStringLiteral("stopped");
    case Runner::Status::StartingSession:
      return QStringLiteral("starting");
    case Runner::Status::WaitingForUI:
      return QStringLiteral("running");
    case Runner::Status::StoppingSession:
      return QStringLiteral("stopping");
    case Runner::Status::NotSetUp:
      return QStringLiteral("setup");
    case Runner::Status::Updating:
      return QStringLiteral("updating");
    default:
      return QStringLiteral("error");
    }
}

bool Service::appWindows() const
{
  return m_runner->appWindows();
}

bool Service::activateInstance()
{
  QDBusMessage call = QDBusMessage::createMethodCall(name, path, name, QStringLiteral("activateWindow"));
  call << QStringList();
  QDBusMessage reply = QDBusConnection::sessionBus().call(call);
  if (reply.type() == QDBusMessage::ErrorMessage)
    {
      std::cerr << "Cannot reach the running instance: " << reply.errorMessage().toStdString() << "\n";
      return false;
    }
  std::cerr << "Showed the running instance\n";
  return true;
}

void Service::activateWindow(const QStringList &args)
{
  m_called = true;
  if (!args.isEmpty() && !args.first().isEmpty())
    Launch(args.first());
  else
    openWindow();
}

void Service::Launch(const QString &package)
{
  m_called = true;
  m_stop_after_removal = false;
  m_runner->launchApp(package);

  // Android's start decides whether the app opens in a window of its own
  // (Runner::start). Not if Android still runs without its session (a
  // crash): the runner's window offers that restart, as in Show.
  if (!m_runner->sessionActive() && !m_runner->orphaned())
    m_runner->start();

  // In the runner's window. Also when Android cannot start (not set up, an
  // update, an error): the window tells why.
  Runner::Status s = m_runner->statusCode();
  if (!m_runner->appWindows() || !m_runner->sessionActive() ||
      s == Runner::Status::NotSetUp || static_cast<int>(s) < 0)
    {
      showWindow();
      return;
    }

  // Android is still starting: the app's starting screen (its icon and
  // name) until the app's own window comes over it (onActiveChanged), so a
  // tap is answered at once, as with App Support
  if (!m_runner->uiReady())
    {
      m_runner->setStartingApp(package);
      m_starting = true;
      m_starting_launched = false;
      showWindow();
    }
}

void Service::openApp(const QString &package)
{
  if (package.isEmpty())
    return;
  m_stop_after_removal = false;
  m_starting = true;
  m_starting_launched = false;
  m_runner->launchApp(package);
}

void Service::onActiveChanged()
{
  // The starting screen has done its job once the app has been opened and
  // the screen is no longer in front: the app's window came over it, or the
  // user went elsewhere while Android was starting (then the app's window
  // is the app's card). Not before the app was opened: leaving the screen
  // during the start must not close it at once, and the app's window may
  // come before "waydroid app launch" returns (appLaunched).
  if (!m_starting || !m_starting_launched || m_view->isActive())
    return;
  // Not at once: as the app's window comes over the runner's, Lipstick hides
  // the runner's window (it stays as a card), and Lipstick 0.37 crashes if
  // the window is closed right after: the size change that the hiding
  // causes reaches the card queued, after the window is gone
  // (WindowPixmapItem::handleWindowSizeChanged; fixed upstream, JB#65639)
  if (!m_close_starting_timer->isActive())
    m_close_starting_timer->start();
}

void Service::closeStartingScreen()
{
  if (!m_starting)
    return;
  m_starting = false;
  // Lipstick hides a window that another one covers, but the window stays,
  // as a card: closed unless the user closed it already or came back to it
  if (m_open && !m_view->isActive())
    {
      m_closing_starting_screen = true;
      m_view->close();
      m_closing_starting_screen = false;
    }
  m_runner->clearStartingApp();
}

void Service::Show()
{
  m_called = true;
  m_stop_after_removal = false;
  // A notification's tap (Waydroid's x-nemo-remote-action-default) while
  // Android runs with a window per app: Android opens the notification's
  // target in the app's own window, which the runner's would cover
  if (m_runner->appWindows() && m_runner->sessionActive() && m_runner->uiReady())
    return;

  openWindow();
}

void Service::openWindow()
{
  // Android has stopped or ended since the instance started: start it again.
  // Not if it still runs without its session (a crash): the window offers
  // that restart, which closes Android's apps. Not during an update either
  // (Runner::start does nothing then).
  if (!m_runner->sessionActive() && !m_runner->orphaned())
    m_runner->start();

  showWindow();
}

void Service::showWindow()
{
  m_stop_after_removal = false;
  // Silica's ApplicationWindow shows the window full screen and raises it
  QQuickItem *window = m_view->rootObject();
  if (!window || !QMetaObject::invokeMethod(window, "activate"))
    m_view->showFullScreen();
}

void Service::Hide()
{
  m_called = true;
  m_view->close();
}

void Service::Stop()
{
  m_called = true;
  m_runner->stopSession();
}

void Service::Update()
{
  m_called = true;
  m_stop_after_removal = false;
  // Not set up: nothing to update; the window offers the setup
  if (!Setup::initialized())
    {
      Show();
      return;
    }

  // Already under way (or failed, and the window offers it again): show it
  if (!m_runner->updating())
    {
      std::cerr << "Updating Android\n";
      // no start meanwhile, also not by the launcher or a notification
      m_runner->setUpdating(true);
      // Android stops first, also when it runs without its session; the
      // update starts once the session has ended (onSessionFinished)
      if (m_runner->sessionActive() || m_runner->orphaned() || m_runner->stoppingOrphaned())
        m_runner->stopSession();
      else
        startUpdate();
    }
  showWindow();
}

void Service::Uninstall(const QString &package)
{
  m_called = true;
  if (!packageName.match(package).hasMatch())
    {
      if (calledFromDBus())
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not an Android package name"));
      return;
    }

  QString error;
  if (!Setup::initialized())
    error = QStringLiteral("NotSetUp");
  else if (m_runner->updating())
    error = QStringLiteral("Updating");
  else if (m_runner->orphaned() || m_runner->stoppingOrphaned())
    error = QStringLiteral("Orphaned");
  if (!error.isEmpty())
    {
      std::cerr << "Cannot uninstall " << package.toStdString() << " now: " << error.toStdString() << "\n";
      if (calledFromDBus())
        sendErrorReply(errorPrefix + error, QStringLiteral("Android cannot uninstall apps now"));
      return;
    }

  Removal removal;
  removal.launcher = !launcherOf(package).isEmpty();
  m_removals.insert(package, removal);
  m_runner->removeApp(package);
  if (calledFromDBus())
    {
      setDelayedReply(true);
      m_uninstall_calls << qMakePair(package, message());
    }

  // Android does not run: it starts without a window, and stops again once
  // the app is gone. Not if the window is open: it shows Android.
  if (!m_runner->sessionActive())
    {
      m_stop_after_removal = !m_open;
      m_runner->start();
    }
}

void Service::onAppRemoved(const QString &package, const QString &error)
{
  for (int i = m_uninstall_calls.size() - 1; i >= 0; --i)
    {
      if (m_uninstall_calls.at(i).first != package)
        continue;
      const QDBusMessage &call = m_uninstall_calls.at(i).second;
      QDBusConnection::sessionBus().send(error.isEmpty() ? call.createReply()
                                                         : call.createErrorReply(errorPrefix + QStringLiteral("Failed"), error));
      m_uninstall_calls.removeAt(i);
    }

  auto it = m_removals.find(package);
  if (it == m_removals.end())
    return;
  // not uninstalled: nothing to wait for
  if (!error.isEmpty())
    m_removals.erase(it);
  else
    it->done.start();
  if (!m_removal_timer->isActive())
    m_removal_timer->start();
}

void Service::checkRemovals()
{
  for (auto it = m_removals.begin(); it != m_removals.end(); )
    {
      const QElapsedTimer &done = it->done;
      const bool gone = done.isValid() &&
          ((done.hasExpired(removalSettleTime) && (!it->launcher || launcherOf(it.key()).isEmpty())) ||
           done.hasExpired(removalMaxTime));
      if (gone)
        it = m_removals.erase(it);
      else
        ++it;
    }
  if (!m_removals.isEmpty() || m_runner->removingApps())
    return;
  m_removal_timer->stop();

  if (m_stop_after_removal && !m_open && m_runner->sessionActive())
    {
      std::cerr << "Stopping Android, which started for uninstalling apps\n";
      m_runner->stopSession();
    }
  m_stop_after_removal = false;
}

void Service::startUpdate()
{
  if (m_setup->state() == Setup::State::Running)
    return;
  m_runner->setUpdating(true);
  m_setup->startUpdate();
}

void Service::onStatusChanged()
{
  QString s = state();
  if (s != m_state)
    {
      m_state = s;
      emit StateChanged(m_state);
    }
}

bool Service::eventFilter(QObject *object, QEvent *event)
{
  if (object == m_view && event->type() == QEvent::Show && !m_open)
    {
      m_open = true;
      m_stop_after_removal = false;
      emit OpenChanged(m_open);
    }
  else if (object == m_view && event->type() == QEvent::Close && m_open)
    {
      m_open = false;
      emit OpenChanged(m_open);

      // Closed while Android does not run: nothing to keep, unless Android
      // is being set up (onSetupStateChanged, onSetupFinished)
      if (!m_runner->sessionActive())
        {
          // Android still runs without its session (a crash): stop it, then
          // quit (onSessionFinished). Quitting at once would take Android's
          // display (our compositor) away, and Android's composer would keep
          // crashing. A restart under way goes on in the background, unless
          // closing stops Android.
          if (m_runner->orphaned() || (m_runner->stoppingOrphaned() && stopOnClose()))
            m_runner->stopSession();
          else if (!m_runner->stoppingOrphaned() && m_setup->state() != Setup::State::Running)
            qApp->quit();
        }
      else if (stopOnClose() && !m_closing_starting_screen)
        m_runner->stopSession();
    }
  return QObject::eventFilter(object, event);
}

void Service::onSessionFinished()
{
  // Uninstalls drop out with the session (Runner::removeApp)
  for (const auto &call: m_uninstall_calls)
    QDBusConnection::sessionBus().send(call.second.createErrorReply(errorPrefix + QStringLiteral("Stopped"),
                                                                    QStringLiteral("Android stopped first")));
  m_uninstall_calls.clear();
  m_removals.clear();
  m_removal_timer->stop();
  m_stop_after_removal = false;

  // Android has stopped for an update (Update): update it now. A session
  // that crashed on its way out left Android running: stop that first;
  // if that is what failed (ErrorUnexpected), no update (no loop), and the
  // window offers a restart as after any crash.
  if (m_runner->updating())
    {
      if (!m_runner->orphaned())
        {
          startUpdate();
          return;
        }
      if (m_runner->statusCode() != Runner::Status::ErrorUnexpected)
        {
          m_runner->stopSession();
          return;
        }
      std::cerr << "Android could not be stopped: no update\n";
      m_runner->setUpdating(false);
    }

  // The window shows how the session ended, and offers a restart
  if (m_open)
    return;

  // Closed: Android ran in the background, for its notifications. If the
  // session crashed and left it running without them, restart it once; after
  // a second crash within 5 minutes, or if closing stops Android, stop it.
  // Not after a stop that failed (ErrorUnexpected): no loop.
  if (m_runner->orphaned() && m_runner->statusCode() != Runner::Status::ErrorUnexpected)
    {
      if (!stopOnClose() && (!m_restarted.isValid() || m_restarted.hasExpired(5 * 60 * 1000)))
        {
          std::cerr << "Restarting Android, which runs without its session\n";
          m_restarted.start();
          m_runner->start();
        }
      else
        m_runner->stopSession();
      return;
    }

  // Nothing left to run in the background
  qApp->quit();
}

bool Service::stopOnClose() const
{
  return m_close_action->value().toString() == QLatin1String("stop");
}

void Service::onSetupStateChanged()
{
  // Failed or cancelled with the window closed: nothing left to do
  Setup::State s = m_setup->state();
  if (s != Setup::State::Running && s != Setup::State::Done && !m_open && !m_runner->sessionActive())
    qApp->quit();
}

void Service::onSetupFinished()
{
  // Android is set up or updated. Closed meanwhile: start Android when the
  // window is opened again (Show) and quit until then.
  m_runner->setUpdating(false);
  if (m_open)
    m_runner->start();
  else if (!m_runner->sessionActive())
    qApp->quit();
}

void Service::onApplicationStateChanged(Qt::ApplicationState state)
{
  // Files copied into Android's storage from Sailfish OS (~/android_storage)
  // reach Android's galleries and pickers only by a scan of the storage. So
  // whenever the window comes to the front while Android runs, Waydroid's
  // root service is asked for one (ScanMedia on its ContainerManager, a patch
  // of the port's Waydroid); it scans if the storage changed since the last
  // scan. Not before Android's UI is up: Android scans at its start anyway.
  if (state != Qt::ApplicationActive || !m_runner->uiReady())
    return;
  QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("id.waydro.Container"),
                                                     QStringLiteral("/ContainerManager"),
                                                     QStringLiteral("id.waydro.ContainerManager"),
                                                     QStringLiteral("ScanMedia"));
  call.setAutoStartService(false);
  QDBusConnection::systemBus().asyncCall(call);
}

void Service::onCloseActionChanged()
{
  // Set to "stop" while Android runs with the window closed: as if it had
  // been closed now. Not at the start: a hidden start (-prestart) has not
  // been closed.
  if (stopOnClose() && !m_open && m_runner->sessionActive())
    m_runner->stopSession();
}
