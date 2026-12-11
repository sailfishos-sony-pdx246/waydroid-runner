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

#include "android.h"
#include "androidstate.h"
#include "appwindows.h"

#include <QCollator>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <algorithm>

namespace {

const QString waydroidService = QStringLiteral("id.waydro.Container");
const QString initializerPath = QStringLiteral("/Initializer");
const QString initializerInterface = QStringLiteral("id.waydro.Initializer");
const QString containerPath = QStringLiteral("/ContainerManager");
const QString containerInterface = QStringLiteral("id.waydro.ContainerManager");

// D-Bus activation may start Waydroid's service first
const int idTimeout = 30 * 1000;

// The Waydroid app's running instance (src/service.h)
const QString runnerService = QStringLiteral("org.sailfishosopen.WaydroidRunner");
const QString runnerPath = QStringLiteral("/org/sailfishosopen/WaydroidRunner");

// Waydroid replies when all is removed; many apps' data take a while
const int removeTimeout = 10 * 60 * 1000;

// a channel file that does not come gives up after
const int channelTimeout = 30 * 1000;

// The Waydroid app replies to an uninstall once Android has done it: after
// Android's start if it did not run (up to a minute), and the removal of the
// app's data (Waydroid's root service gives up after 2 minutes)
const int uninstallTimeout = 4 * 60 * 1000;

const QString runnerErrorPrefix = QStringLiteral("org.sailfishosopen.WaydroidRunner.Error.");

// Free space an update needs beyond its download: Waydroid unpacks the new
// system image over the old one while the zip is still there, and the new
// one may be larger
const qint64 updateMargin = 1000LL * 1000 * 1000;

// The keys of a launcher's [Desktop Entry]. Not QSettings: it would read a
// name with a comma as a list.
QHash<QString, QString> desktopEntry(const QString &path)
{
  QHash<QString, QString> values;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return values;
  bool inEntry = false;
  while (!file.atEnd())
    {
      const QString line = QString::fromUtf8(file.readLine()).trimmed();
      if (line.startsWith(QLatin1Char('[')))
        {
          inEntry = line == QLatin1String("[Desktop Entry]");
          continue;
        }
      const int eq = line.indexOf(QLatin1Char('='));
      if (!inEntry || eq <= 0)
        continue;
      const QString key = line.left(eq).trimmed();
      if (!values.contains(key))
        values.insert(key, line.mid(eq + 1).trimmed());
    }
  return values;
}

qint64 filesSize(const QString &dir)
{
  qint64 size = 0;
  for (const QFileInfo &f: QDir(dir).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks))
    size += f.size();
  return size;
}

}

Android::Android(QObject *parent):
  QObject(parent)
{
  refresh();

  // The Waydroid app's Android: its state while the app runs
  QDBusConnection session = QDBusConnection::sessionBus();
  session.connect(runnerService, runnerPath, runnerService, QStringLiteral("StateChanged"),
                  this, SLOT(onRunnerStateChanged(QString)));
  m_runner_watcher = new QDBusServiceWatcher(runnerService, session,
                                             QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(m_runner_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &Android::readRunnerState);
  readRunnerState();
}

void Android::readRunnerState()
{
  QDBusConnection session = QDBusConnection::sessionBus();
  if (!session.interface() || !session.interface()->isServiceRegistered(runnerService))
    {
      onRunnerStateChanged(QString());
      return;
    }
  QDBusMessage get = QDBusMessage::createMethodCall(runnerService, runnerPath,
                                                    QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
  get << runnerService << QStringLiteral("State");
  get.setAutoStartService(false);
  QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(session.asyncCall(get), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
      QDBusPendingReply<QDBusVariant> reply = *w;
      w->deleteLater();
      onRunnerStateChanged(reply.isError() ? QString() : reply.value().variant().toString());
    });
}

void Android::onRunnerStateChanged(const QString &state)
{
  // decided at each start of Android, before "starting"
  if (state == QLatin1String("starting") || state == QLatin1String("running"))
    readRunnerAppWindows();
  if (state == m_runner_state)
    return;
  m_runner_state = state;
  emit runnerStateChanged();
}

void Android::readRunnerAppWindows()
{
  QDBusMessage get = QDBusMessage::createMethodCall(runnerService, runnerPath,
                                                    QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
  get << runnerService << QStringLiteral("AppWindows");
  get.setAutoStartService(false);
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
      QDBusPendingReply<QDBusVariant> reply = *w;
      w->deleteLater();
      // an app without the property runs Android in its window
      const bool appWindows = !reply.isError() && reply.value().variant().toBool();
      if (appWindows == m_runner_app_windows)
        return;
      m_runner_app_windows = appWindows;
      emit runnerAppWindowsChanged();
    });
}

void Android::stopAndroid()
{
  QDBusMessage stop = QDBusMessage::createMethodCall(runnerService, runnerPath, runnerService,
                                                     QStringLiteral("Stop"));
  stop.setAutoStartService(false);
  QDBusConnection::sessionBus().asyncCall(stop);
}

void Android::openAndroidSettings()
{
  QDBusMessage launch = QDBusMessage::createMethodCall(runnerService, runnerPath, runnerService,
                                                       QStringLiteral("Launch"));
  launch << QStringLiteral("com.android.settings");
  QDBusConnection::sessionBus().asyncCall(launch, idTimeout);
}

void Android::readUserApps()
{
  if (!m_set_up)
    {
      if (!m_user_apps.isEmpty())
        {
          m_user_apps.clear();
          emit userAppsChanged();
        }
      return;
    }
  if (m_reading_apps)
    {
      m_read_apps_again = true;
      return;
    }
  m_reading_apps = true;

  QDBusMessage call = QDBusMessage::createMethodCall(waydroidService, containerPath, containerInterface,
                                                     QStringLiteral("GetUserApps"));
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, idTimeout), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, &Android::onUserAppsReply);
}

void Android::onUserAppsReply(QDBusPendingCallWatcher *watcher)
{
  QDBusPendingReply<QStringList> reply = *watcher;
  watcher->deleteLater();
  m_reading_apps = false;
  if (m_read_apps_again)
    {
      m_read_apps_again = false;
      readUserApps();
      return;
    }
  if (reply.isError())
    {
      // UnknownMethod: a Waydroid without it, the list stays empty
      qWarning() << "Reading the installed Android apps failed:" << reply.error().name()
                 << reply.error().message();
      return;
    }

  struct App
  {
    QString packageName;
    QString name;
    QString icon;
  };
  QVector<App> apps;
  QStringList packages = reply.value();
  for (const QString &package: packages)
    {
      App app{package, package, QString()};
      // Waydroid's launcher for the app (user_manager): Name and Icon
      const QString launcher = QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                                                      QStringLiteral("waydroid.%1.desktop").arg(package));
      if (!launcher.isEmpty())
        {
          const QHash<QString, QString> entry = desktopEntry(launcher);
          if (!entry.value(QStringLiteral("Name")).isEmpty())
            app.name = entry.value(QStringLiteral("Name"));
          const QString icon = entry.value(QStringLiteral("Icon"));
          if (icon.startsWith(QLatin1Char('/')))
            app.icon = QUrl::fromLocalFile(icon).toString();
        }
      apps << app;
    }
  QCollator collator;
  collator.setCaseSensitivity(Qt::CaseInsensitive);
  collator.setNumericMode(true);
  std::sort(apps.begin(), apps.end(), [&collator](const App &a, const App &b) {
      const int order = collator.compare(a.name, b.name);
      return order != 0 ? order < 0 : a.packageName < b.packageName;
    });

  QVariantList list;
  for (const App &app: apps)
    {
      QVariantMap entry;
      entry.insert(QStringLiteral("packageName"), app.packageName);
      entry.insert(QStringLiteral("name"), app.name);
      entry.insert(QStringLiteral("icon"), app.icon);
      list << entry;
    }
  if (list != m_user_apps)
    {
      m_user_apps = list;
      emit userAppsChanged();
    }

}

void Android::uninstallApp(const QString &packageName)
{
  if (m_uninstalling.contains(packageName))
    return;
  m_uninstalling << packageName;
  m_uninstall_error.clear();
  emit uninstallingChanged();

  // D-Bus activation starts the Waydroid app if it does not run
  QDBusMessage call = QDBusMessage::createMethodCall(runnerService, runnerPath, runnerService,
                                                     QStringLiteral("Uninstall"));
  call << packageName;
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, uninstallTimeout), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, packageName](QDBusPendingCallWatcher *w) {
      QDBusPendingReply<> reply = *w;
      w->deleteLater();
      m_uninstalling.removeAll(packageName);
      if (reply.isError())
        {
          QDBusError e = reply.error();
          qWarning() << "The Waydroid app did not uninstall" << packageName << ":" << e.name() << e.message();
          QString name = packageName;
          for (const QVariant &app: m_user_apps)
            {
              const QVariantMap entry = app.toMap();
              if (entry.value(QStringLiteral("packageName")).toString() == packageName)
                name = entry.value(QStringLiteral("name")).toString();
            }
          // UnknownMethod: the instance still runs the app's version from
          // before its package was updated
          if (e.type() == QDBusError::UnknownMethod)
            m_uninstall_error = tr("The running Waydroid app is an older version. Stop Android, close the app, then try again.");
          else if (e.name() == runnerErrorPrefix + QLatin1String("Updating"))
            m_uninstall_error = tr("Android is being updated. Try again afterwards.");
          else if (e.name() == runnerErrorPrefix + QLatin1String("Orphaned"))
            m_uninstall_error = tr("Android runs without the Waydroid app's session. Open Waydroid and restart Android, then try again.");
          else if (e.name() == runnerErrorPrefix + QLatin1String("Stopped"))
            m_uninstall_error = tr("%1 was not uninstalled: Android stopped first.").arg(name);
          else if (e.name() == runnerErrorPrefix + QLatin1String("Failed"))
            m_uninstall_error = tr("%1 was not uninstalled. Android says: %2").arg(name, e.message());
          else if (e.type() == QDBusError::NoReply || e.type() == QDBusError::Timeout)
            m_uninstall_error = tr("%1 was not uninstalled: Android did not answer.").arg(name);
          else
            m_uninstall_error = tr("The Waydroid app did not start.");
        }
      emit uninstallingChanged();
      readUserApps();
    });
}

void Android::refresh()
{
  bool set_up = AndroidState::isSetUp();
  bool google_apps = set_up && AndroidState::withGoogleApps(AndroidState::readConfig());
  qint64 used = filesSize(AndroidState::workDir() + QStringLiteral("/images")) +
      filesSize(AndroidState::workDir() + QStringLiteral("/cache_http"));
  if (set_up != m_set_up || google_apps != m_google_apps || used != m_bytes_used)
    {
      m_set_up = set_up;
      m_google_apps = google_apps;
      m_bytes_used = used;
      emit filesChanged();
    }

  // A window for each app: not offered without the display driver for them
  // or without alien_manager. The driver and the images can differ for a
  // while: the images come with an update of Android, the driver with the
  // system's packages.
  const AppWindowsSupport support = appWindowsSupport();
  const bool supported = support != AppWindowsSupport::NoDriver &&
      support != AppWindowsSupport::NoAlienManager;
  QString unavailable;
  if (support == AppWindowsSupport::SwitchedOff)
    unavailable = tr("Switched off for all users of this phone in Waydroid's configuration (persist.waydroid.alien_windows in /var/lib/waydroid/waydroid.cfg). Android runs in the Waydroid window.");
  else if (support == AppWindowsSupport::OtherImages)
    unavailable = tr("Not available with the installed build of Android: the display driver for app windows was made for another build. Android runs in the Waydroid window until the two match again after an update.");
  if (supported != m_app_windows_supported || unavailable != m_app_windows_unavailable)
    {
      m_app_windows_supported = supported;
      m_app_windows_unavailable = unavailable;
      emit appWindowsChanged();
    }
}

void Android::readGoogleServicesId()
{
  if (m_reading_id)
    return;
  m_reading_id = true;
  m_id_error.clear();
  emit googleServicesIdChanged();

  QDBusMessage call = QDBusMessage::createMethodCall(waydroidService, containerPath, containerInterface,
                                                     QStringLiteral("GetGoogleServicesId"));
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, idTimeout), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, &Android::onGoogleServicesIdReply);
}

void Android::onGoogleServicesIdReply(QDBusPendingCallWatcher *watcher)
{
  QDBusPendingReply<QString> reply = *watcher;
  watcher->deleteLater();
  m_reading_id = false;

  if (reply.isError())
    {
      QDBusError e = reply.error();
      qWarning() << "Reading Google Play's device ID failed:" << e.name() << e.message();
      if (e.type() == QDBusError::UnknownMethod)
        m_id_error = tr("This version of Waydroid cannot read the ID.");
      else
        m_id_error = tr("The ID could not be read.");
    }
  else
    {
      m_google_services_id = reply.value();
    }
  emit googleServicesIdChanged();
}

void Android::remove()
{
  if (m_state == State::Removing)
    return;

  setState(State::Removing);

  // The Waydroid app, if it runs: close its window, so that it quits once
  // Waydroid has ended its session. It is not started for this.
  QDBusConnection session = QDBusConnection::sessionBus();
  if (session.interface() && session.interface()->isServiceRegistered(runnerService))
    {
      QDBusMessage hide = QDBusMessage::createMethodCall(runnerService, runnerPath, runnerService,
                                                         QStringLiteral("Hide"));
      hide.setAutoStartService(false);
      session.asyncCall(hide);
    }

  QDBusMessage call = QDBusMessage::createMethodCall(waydroidService, initializerPath, initializerInterface,
                                                     QStringLiteral("Remove"));
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, removeTimeout), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, &Android::onRemoveReply);
}

void Android::onRemoveReply(QDBusPendingCallWatcher *watcher)
{
  QDBusPendingReply<> reply = *watcher;
  watcher->deleteLater();
  refresh();

  if (!reply.isError())
    {
      // Android's data and with it the ID are gone; a new setup gets a new one
      if (!m_google_services_id.isEmpty())
        {
          m_google_services_id.clear();
          emit googleServicesIdChanged();
        }
      setState(State::Removed);
      return;
    }

  QDBusError e = reply.error();
  qWarning() << "Removing Android failed:" << e.name() << e.message();
  // D-Bus activation starts Waydroid's service through systemd; when that
  // start fails, the bus only times out the activation
  if (e.type() == QDBusError::ServiceUnknown)
    setState(State::Failed, tr("Waydroid's service is not available."), e.message());
  else if (e.type() == QDBusError::TimedOut || e.name().startsWith(QLatin1String("org.freedesktop.DBus.Error.Spawn")))
    setState(State::Failed, tr("Waydroid's service did not start."), e.message());
  else if (e.type() == QDBusError::NoReply || e.type() == QDBusError::Timeout ||
           e.type() == QDBusError::Disconnected)
    setState(State::Failed, tr("Waydroid did not finish removing Android."), e.message());
  else if (e.type() == QDBusError::UnknownMethod)
    setState(State::Failed, tr("This version of Waydroid cannot remove Android."), e.message());
  else
    setState(State::Failed, tr("Android could not be removed."), e.message());
}

void Android::checkForUpdate()
{
  if (m_update_state == UpdateState::Checking)
    return;
  refresh();

  const QMap<QString, QString> config = AndroidState::readConfig();
  const QMap<QString, QString> channels = AndroidState::readChannels();
  const QString arch = config.value(QStringLiteral("arch"));
  const QString systemOta = config.value(QStringLiteral("system_ota"));
  const QString vendorOta = config.value(QStringLiteral("vendor_ota"));
  m_installed_build = config.value(QStringLiteral("system_datetime")).toLongLong();
  m_update_error.clear();

  // Not set up, or from pre-installed images (channel files "None"): there
  // is nothing to download
  if (!m_set_up || arch.isEmpty() || !systemOta.endsWith(QLatin1String(".json")) ||
      !vendorOta.endsWith(QLatin1String(".json")))
    {
      setUpdateState(UpdateState::Unknown);
      return;
    }

  // The channel files that the update's setup will use (setup_config in
  // Waydroid's tools/actions/initializer.py): channels.cfg's channels with
  // Android's system type, and the vendor file of Android's setup (the setup
  // would try one named after ro.product.device first; the port's channel
  // has none). A channel file that is not the installed one starts from
  // datetime 0: everything on it is new.
  const QString type = AndroidState::withGoogleApps(config) ? QStringLiteral("GAPPS") : QStringLiteral("VANILLA");
  const QString systemUrl = channels.value(QStringLiteral("system_channel")) + QLatin1Char('/') +
      channels.value(QStringLiteral("rom_type")) + QStringLiteral("/waydroid_") + arch + QLatin1Char('/') +
      type + QStringLiteral(".json");
  const QString vendorUrl = channels.value(QStringLiteral("vendor_channel")) + QStringLiteral("/waydroid_") +
      arch + QLatin1Char('/') + vendorOta.section(QLatin1Char('/'), -1);
  m_system_installed = systemUrl == systemOta ? config.value(QStringLiteral("system_datetime")).toLongLong() : 0;
  m_vendor_installed = vendorUrl == vendorOta ? config.value(QStringLiteral("vendor_datetime")).toLongLong() : 0;

  m_system = Entry();
  m_vendor = Entry();
  m_pending = 2;
  setUpdateState(UpdateState::Checking);
  fetchChannel(systemUrl, true);
  fetchChannel(vendorUrl, false);
}

void Android::fetchChannel(const QString &url, bool system)
{
  if (!m_network)
    m_network = new QNetworkAccessManager(this);

  QNetworkRequest request{QUrl(url)};
  request.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
  QNetworkReply *reply = m_network->get(request);
  QTimer::singleShot(channelTimeout, reply, &QNetworkReply::abort);
  connect(reply, &QNetworkReply::finished, this, [this, reply, system]() { onChannelReply(reply, system); });
}

void Android::onChannelReply(QNetworkReply *reply, bool system)
{
  reply->deleteLater();

  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->error() != QNetworkReply::NoError || status != 200)
    {
      qWarning() << "Checking for an update of Android failed:" << reply->url().toString() << status
                 << reply->errorString();
      if (m_update_error.isEmpty())
        m_update_error = status > 0
            ? tr("The download channel answered with an error (HTTP %1).").arg(status)
            : tr("No connection to the download channel. Check the network connection.");
    }
  else
    {
      // Waydroid downloads the first entry newer than the installed image
      // (images.get in tools/helpers/images.py)
      const QJsonArray entries = QJsonDocument::fromJson(reply->readAll()).object()
          .value(QStringLiteral("response")).toArray();
      if (entries.isEmpty() && m_update_error.isEmpty())
        m_update_error = tr("The download channel lists no Android images.");

      Entry found;
      const qint64 installed = system ? m_system_installed : m_vendor_installed;
      for (const QJsonValue &v: entries)
        {
          const QJsonObject e = v.toObject();
          const qint64 datetime = static_cast<qint64>(e.value(QStringLiteral("datetime")).toDouble());
          if (datetime > installed)
            {
              found.datetime = datetime;
              found.size = static_cast<qint64>(e.value(QStringLiteral("size")).toDouble());
              break;
            }
        }
      (system ? m_system : m_vendor) = found;
    }

  if (--m_pending > 0)
    return;

  if (!m_update_error.isEmpty())
    {
      setUpdateState(UpdateState::CheckFailed);
      return;
    }

  m_update_build = m_system.datetime;
  m_update_bytes = m_system.size + m_vendor.size;

  // /var/lib/waydroid may be a link to another file system (/home)
  m_bytes_free = -1;
  QString dir = QFileInfo(AndroidState::workDir()).canonicalFilePath();
  if (!dir.isEmpty())
    {
      QStorageInfo storage(dir);
      if (storage.isValid())
        m_bytes_free = storage.bytesAvailable();
    }

  setUpdateState(m_system.datetime > 0 || m_vendor.datetime > 0 ? UpdateState::Available : UpdateState::UpToDate);
}

qint64 Android::updateBytesNeeded() const
{
  return m_update_bytes + updateMargin;
}

void Android::update()
{
  if (!m_update_error.isEmpty())
    {
      m_update_error.clear();
      emit updateChanged();
    }

  // D-Bus activation starts the Waydroid app if it does not run; started for
  // this, it does not start Android first
  QDBusMessage call = QDBusMessage::createMethodCall(runnerService, runnerPath, runnerService,
                                                     QStringLiteral("Update"));
  QDBusPendingCallWatcher *watcher =
      new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, idTimeout), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, &Android::onUpdateReply);
}

void Android::onUpdateReply(QDBusPendingCallWatcher *watcher)
{
  QDBusPendingReply<> reply = *watcher;
  watcher->deleteLater();
  if (!reply.isError())
    return;

  QDBusError e = reply.error();
  qWarning() << "The Waydroid app did not update Android:" << e.name() << e.message();
  // UnknownMethod: the instance still runs the app's version from before its
  // package was updated
  m_update_error = e.type() == QDBusError::UnknownMethod
      ? tr("The running Waydroid app is an older version. Stop Android, close the app, then try again.")
      : tr("The Waydroid app did not start.");
  emit updateChanged();
}

void Android::setUpdateState(UpdateState state)
{
  m_update_state = state;
  emit updateChanged();
}

void Android::setState(State state, const QString &error, const QString &detail)
{
  if (state == m_state && error == m_error && detail == m_error_detail)
    return;
  m_state = state;
  m_error = error;
  m_error_detail = detail;
  emit stateChanged();
}
