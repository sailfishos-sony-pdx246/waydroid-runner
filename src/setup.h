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

#ifndef SETUP_H
#define SETUP_H

#include <QObject>
#include <QString>

class QDBusPendingCallWatcher;

// Sets Android up the first time, and updates it. Waydroid's root service
// (waydroid container) runs its own setup, waydroid init, for any user
// through D-Bus: id.waydro.Initializer on the system bus. It downloads the
// system and vendor images from the channels named in the call, checks their
// SHA-256 and unpacks them. It asks for no authorization when the channels
// are those of /usr/share/waydroid-extra/channels.cfg, so the call passes
// exactly these. The system image comes without or with Google apps,
// Waydroid's system types VANILLA and GAPPS: Init does not check the type, so
// the user chooses (googleApps; channels.cfg's system_type is the default).
//
// The update is the same setup again, with the system type Android has. With
// the same channel files, Waydroid downloads only images newer than the
// installed ones (images.get in tools/helpers/images.py), as waydroid upgrade
// does, and unpacks them over the old ones. Android's data, in the user's
// home, stays. Android must not run meanwhile (Service::Update).
class Setup : public QObject
{
  Q_OBJECT

  Q_PROPERTY(State state READ state NOTIFY stateChanged)
  // an update of Android that is set up (startUpdate), not its first setup
  Q_PROPERTY(bool update READ update NOTIFY updateChanged)
  // Cancel stops Waydroid's setup; not while an update unpacks over the old
  // images
  Q_PROPERTY(bool canCancel READ canCancel NOTIFY progressChanged)
  // nothing has been unpacked yet: after an update that did not finish,
  // Android's images are the old ones and Android can start
  Q_PROPERTY(bool imagesUnchanged READ imagesUnchanged NOTIFY progressChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)
  Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY stateChanged)
  Q_PROPERTY(QString step READ step NOTIFY progressChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(QString detail READ detail NOTIFY progressChanged)
  Q_PROPERTY(qint64 bytesFree READ bytesFree NOTIFY spaceChanged)
  Q_PROPERTY(bool googleApps READ googleApps WRITE setGoogleApps NOTIFY googleAppsChanged)
  Q_PROPERTY(qint64 bytesDownload READ bytesDownload NOTIFY googleAppsChanged)
  Q_PROPERTY(qint64 bytesNeeded READ bytesNeeded NOTIFY googleAppsChanged)

public:
  enum class State
  {
    Idle = 0,       // not started yet
    Running = 1,
    Failed = 2,
    Cancelled = 3,
    Done = 4,
  };
  Q_ENUM(State)

  explicit Setup(QObject *parent = nullptr);

  // Waydroid's own test (is_initialized in tools/actions/initializer.py)
  static bool initialized();

  // Sets Android up
  Q_INVOKABLE void start();
  // Updates Android that is set up
  Q_INVOKABLE void startUpdate();
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void updateSpace();

  State state() const { return m_state; }
  bool update() const { return m_update; }
  bool canCancel() const;
  bool imagesUnchanged() const { return !m_unpacked; }
  QString error() const { return m_error; }
  QString errorDetail() const { return m_error_detail; }
  QString step() const { return m_step; }
  // of the current download, 0 to 1; -1 while nothing is downloaded
  double progress() const { return m_progress; }
  QString detail() const { return m_detail; }
  // free space where Waydroid keeps the images; -1 if unknown
  qint64 bytesFree() const { return m_bytes_free; }
  // Android with Google apps (Google Play); not changed while it runs
  bool googleApps() const { return m_google_apps; }
  void setGoogleApps(bool googleApps);
  // the images' zips, and the free space their setup needs
  qint64 bytesDownload() const;
  qint64 bytesNeeded() const;

signals:
  void stateChanged();
  void updateChanged();
  void progressChanged();
  void spaceChanged();
  void googleAppsChanged();
  // Android is set up or updated: the session can start
  void finished();

private slots:
  void onProgress(const QString &message);
  void onFinished();
  void onInterrupted();
  void onInitReply(QDBusPendingCallWatcher *watcher);

private:
  // Waydroid's setup through D-Bus, for start() and startUpdate()
  void begin();
  void setState(State state, const QString &error = QString(), const QString &detail = QString());
  void setStep(const QString &step, double progress = -1, const QString &detail = QString());
  QString describe(const QString &failure) const;

  State   m_state{State::Idle};
  bool    m_update{false};
  // Waydroid unpacks an image (its "Extracting" line until the next download)
  bool    m_unpacking{false};
  // and has begun to since the setup started
  bool    m_unpacked{false};
  QString m_error;
  QString m_error_detail;
  QString m_step;
  double  m_progress{-1};
  QString m_detail;
  // the last line of the traceback that Waydroid reported
  QString m_failure;
  qint64  m_bytes_free{-1};
  bool    m_google_apps{false};
  bool    m_cancel_requested{false};
  bool    m_signals_connected{false};
};

#endif // SETUP_H
