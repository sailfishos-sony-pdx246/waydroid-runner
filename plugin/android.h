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

#ifndef ANDROID_H
#define ANDROID_H

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class QDBusPendingCallWatcher;
class QDBusServiceWatcher;
class QNetworkAccessManager;
class QNetworkReply;

// Settings > Apps > Waydroid: whether Android is set up, its update, and its
// removal.
// Updates: checkForUpdate asks the download channels whether they offer
// images newer than the installed ones, as the Waydroid app's update will
// (Setup::startUpdate in the app: Waydroid's setup again with
// channels.cfg's channels and Android's system type). update() has the
// Waydroid app run it (org.sailfishosopen.WaydroidRunner.Update): the app
// stops Android, shows the progress and starts Android again.
// Waydroid's root service removes Android (id.waydro.Initializer.Remove, a
// patch of this port's Waydroid): it stops Android, deletes Android's images
// and the container's files, and this user's Android data and the launchers
// of Android's apps. The Waydroid app then offers Android's setup again.
// For Android with Google apps, the ID that Google Play's registration of
// uncertified devices asks for: Waydroid's root service reads it from this
// user's Android data (id.waydro.ContainerManager.GetGoogleServicesId,
// another patch of this port's Waydroid).
// The Android apps that this user installed, to uninstall them: Sailfish OS's
// home screen cannot (its uninstall button is App Support's). Waydroid's root
// service lists them, not Android's own (id.waydro.ContainerManager.GetUserApps,
// a third patch); the Waydroid app uninstalls them
// (org.sailfishosopen.WaydroidRunner.Uninstall).
class Android : public QObject
{
  Q_OBJECT

  Q_PROPERTY(bool setUp READ setUp NOTIFY filesChanged)
  Q_PROPERTY(UpdateState updateState READ updateState NOTIFY updateChanged)
  Q_PROPERTY(QString updateError READ updateError NOTIFY updateChanged)
  Q_PROPERTY(qint64 installedBuild READ installedBuild NOTIFY updateChanged)
  Q_PROPERTY(qint64 updateBuild READ updateBuild NOTIFY updateChanged)
  Q_PROPERTY(qint64 updateBytes READ updateBytes NOTIFY updateChanged)
  Q_PROPERTY(qint64 updateBytesNeeded READ updateBytesNeeded NOTIFY updateChanged)
  Q_PROPERTY(qint64 bytesFree READ bytesFree NOTIFY updateChanged)
  Q_PROPERTY(bool googleApps READ googleApps NOTIFY filesChanged)
  Q_PROPERTY(qint64 bytesUsed READ bytesUsed NOTIFY filesChanged)
  Q_PROPERTY(State state READ state NOTIFY stateChanged)
  // Android in the Waydroid app: "running", "starting", "stopping",
  // "stopped", "setup", "updating" or "error" (its D-Bus State); empty while
  // the app does not run
  Q_PROPERTY(QString runnerState READ runnerState NOTIFY runnerStateChanged)
  // Whether the Android that runs or starts has a window per app (the
  // app's D-Bus AppWindows), while runnerState is "starting" or "running"
  Q_PROPERTY(bool runnerAppWindows READ runnerAppWindows NOTIFY runnerAppWindowsChanged)
  // A window for each Android app (src/appwindows.h): whether this phone
  // has them, that is Android's display driver for them is installed and
  // lipstick offers alien_manager; and if it has them, why they cannot be
  // used now (empty if they can). The setting itself is the dconf key
  // appWindowsKey, which the page reads and writes.
  Q_PROPERTY(bool appWindowsSupported READ appWindowsSupported NOTIFY appWindowsChanged)
  Q_PROPERTY(QString appWindowsUnavailable READ appWindowsUnavailable NOTIFY appWindowsChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY stateChanged)
  Q_PROPERTY(QString googleServicesId READ googleServicesId NOTIFY googleServicesIdChanged)
  Q_PROPERTY(bool readingGoogleServicesId READ readingGoogleServicesId NOTIFY googleServicesIdChanged)
  Q_PROPERTY(QString googleServicesIdError READ googleServicesIdError NOTIFY googleServicesIdChanged)
  // A map for each app: "packageName", "name" and "icon" (a URL, empty
  // without one), sorted by name; name and icon from the app's launcher.
  // Empty until read (readUserApps), and with a Waydroid without the method.
  Q_PROPERTY(QVariantList userApps READ userApps NOTIFY userAppsChanged)
  // The apps being uninstalled (uninstallApp), and why the last uninstall
  // failed
  Q_PROPERTY(QStringList uninstalling READ uninstalling NOTIFY uninstallingChanged)
  Q_PROPERTY(QString uninstallError READ uninstallError NOTIFY uninstallingChanged)

public:
  enum class State
  {
    Idle = 0,
    Removing = 1,
    Removed = 2,
    Failed = 3,
  };
  Q_ENUM(State)

  enum class UpdateState
  {
    // not checked, or nothing to check: Android is not set up, or not from a
    // download channel (pre-installed images)
    Unknown = 0,
    Checking = 1,
    UpToDate = 2,
    Available = 3,
    CheckFailed = 4,
  };
  Q_ENUM(UpdateState)

  explicit Android(QObject *parent = nullptr);

  bool setUp() const { return m_set_up; }
  // the system image with Google apps (Waydroid's system type GAPPS)
  bool googleApps() const { return m_google_apps; }
  // Android's images and an unfinished setup's downloads. Not Android's
  // data: it belongs to Android's users and cannot be read from here.
  qint64 bytesUsed() const { return m_bytes_used; }
  State state() const { return m_state; }
  QString error() const { return m_error; }
  QString errorDetail() const { return m_error_detail; }
  // empty until Android has started with Google apps and a network
  QString googleServicesId() const { return m_google_services_id; }
  bool readingGoogleServicesId() const { return m_reading_id; }
  QString googleServicesIdError() const { return m_id_error; }

  UpdateState updateState() const { return m_update_state; }
  // why the check failed, or the Waydroid app did not start the update
  QString updateError() const { return m_update_error; }
  // build times of the installed system image and of the newer one, in
  // seconds since 1970; 0 if unknown, or if only the vendor image is newer
  qint64 installedBuild() const { return m_installed_build; }
  qint64 updateBuild() const { return m_update_build; }
  // the update's download, and the free space it needs
  qint64 updateBytes() const { return m_update_bytes; }
  qint64 updateBytesNeeded() const;
  // free space where Waydroid keeps the images; -1 if unknown
  qint64 bytesFree() const { return m_bytes_free; }
  QString runnerState() const { return m_runner_state; }
  bool runnerAppWindows() const { return m_runner_app_windows; }
  bool appWindowsSupported() const { return m_app_windows_supported; }
  QString appWindowsUnavailable() const { return m_app_windows_unavailable; }
  QVariantList userApps() const { return m_user_apps; }
  QStringList uninstalling() const { return m_uninstalling; }
  QString uninstallError() const { return m_uninstall_error; }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void remove();
  Q_INVOKABLE void readGoogleServicesId();
  Q_INVOKABLE void checkForUpdate();
  Q_INVOKABLE void update();
  // Stop Android: its apps close. Through the Waydroid app, which is not
  // started for this.
  Q_INVOKABLE void stopAndroid();
  // Android's Settings app (apps' permissions, storage, uninstalling them),
  // opened through the Waydroid app, which starts Android if needed
  Q_INVOKABLE void openAndroidSettings();
  Q_INVOKABLE void readUserApps();
  // Through the Waydroid app, which starts Android for it if needed (and
  // stops it again afterwards), and replies once it is done
  Q_INVOKABLE void uninstallApp(const QString &packageName);

signals:
  void runnerStateChanged();
  void runnerAppWindowsChanged();
  void appWindowsChanged();
  void filesChanged();
  void stateChanged();
  void googleServicesIdChanged();
  void updateChanged();
  void userAppsChanged();
  void uninstallingChanged();

private slots:
  void onRunnerStateChanged(const QString &state);
  void readRunnerState();
  void readRunnerAppWindows();
  void onRemoveReply(QDBusPendingCallWatcher *watcher);
  void onGoogleServicesIdReply(QDBusPendingCallWatcher *watcher);
  void onUpdateReply(QDBusPendingCallWatcher *watcher);
  void onUserAppsReply(QDBusPendingCallWatcher *watcher);

private:
  // the entry of a channel file that Waydroid would download (the first one
  // newer than the installed image), none if datetime is 0
  struct Entry
  {
    qint64 datetime{0};
    qint64 size{0};
  };

  void fetchChannel(const QString &url, bool system);
  void onChannelReply(QNetworkReply *reply, bool system);
  void setUpdateState(UpdateState state);
  void setState(State state, const QString &error = QString(), const QString &detail = QString());

  bool    m_set_up{false};
  bool    m_google_apps{false};
  qint64  m_bytes_used{0};
  State   m_state{State::Idle};
  QString m_error;
  QString m_error_detail;
  QString m_google_services_id;
  bool    m_reading_id{false};
  QString m_id_error;

  QNetworkAccessManager *m_network{nullptr};
  UpdateState m_update_state{UpdateState::Unknown};
  QString m_update_error;
  // replies still to come, and the installed images' build times as the
  // update counts them
  int     m_pending{0};
  qint64  m_system_installed{0};
  qint64  m_vendor_installed{0};
  Entry   m_system;
  Entry   m_vendor;
  qint64  m_installed_build{0};
  qint64  m_update_build{0};
  qint64  m_update_bytes{0};
  qint64  m_bytes_free{-1};
  QString m_runner_state;
  bool    m_runner_app_windows{false};
  QDBusServiceWatcher *m_runner_watcher{nullptr};
  bool    m_app_windows_supported{false};
  QString m_app_windows_unavailable;
  QVariantList m_user_apps;
  bool    m_reading_apps{false};
  bool    m_read_apps_again{false};
  QStringList m_uninstalling;
  QString m_uninstall_error;
};

#endif // ANDROID_H
