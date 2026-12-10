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

#ifndef ANDROIDSTATE_H
#define ANDROIDSTATE_H

#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QString>
#include <QTextStream>

// Where Waydroid keeps Android (tools/config/__init__.py: its work
// directory, a link to /home/waydroid in this packaging), whether Android
// is set up there (Waydroid's own test, is_initialized in
// tools/actions/initializer.py), and Waydroid's configuration files. Shared
// by the app (Setup) and the settings page's plugin (Android).
namespace AndroidState {

inline QString workDir()
{
  return QStringLiteral("/var/lib/waydroid");
}

inline bool isSetUp()
{
  return QFileInfo(workDir() + QStringLiteral("/waydroid.cfg")).isFile() &&
      QFileInfo(workDir() + QStringLiteral("/rootfs")).isDir();
}

// One section of a file as Waydroid reads it (Python's configparser): "key =
// value" or "key: value", keys in lower case, values stripped
inline QMap<QString, QString> readSection(const QString &file, const QString &section)
{
  QMap<QString, QString> values;
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    return values;

  const QString header = QLatin1Char('[') + section + QLatin1Char(']');
  QTextStream in(&f);
  bool inSection = false;
  while (!in.atEnd())
    {
      QString line = in.readLine().trimmed();
      if (line.isEmpty() || line.startsWith('#') || line.startsWith(';'))
        continue;
      if (line.startsWith('['))
        {
          inSection = (line == header);
          continue;
        }
      if (!inSection)
        continue;
      int eq = line.indexOf('='), colon = line.indexOf(':');
      int d = eq < 0 ? colon : (colon < 0 ? eq : qMin(eq, colon));
      if (d <= 0)
        continue;
      values.insert(line.left(d).trimmed().toLower(), line.mid(d + 1).trimmed());
    }
  return values;
}

// The channels Waydroid downloads Android from by default: the section
// [channels] of /usr/share/waydroid-extra/channels.cfg, Waydroid's defaults
// for what is missing (tools/config/__init__.py). Waydroid's setup over
// D-Bus asks for no authorization if its channels equal these.
inline QMap<QString, QString> readChannels()
{
  QMap<QString, QString> c;
  c[QStringLiteral("system_channel")] = QStringLiteral("https://ota.waydro.id/system");
  c[QStringLiteral("vendor_channel")] = QStringLiteral("https://ota.waydro.id/vendor");
  c[QStringLiteral("rom_type")] = QStringLiteral("lineage");
  c[QStringLiteral("system_type")] = QStringLiteral("VANILLA");

  const QMap<QString, QString> file =
      readSection(QStringLiteral("/usr/share/waydroid-extra/channels.cfg"), QStringLiteral("channels"));
  for (auto i = file.constBegin(); i != file.constEnd(); ++i)
    if (c.contains(i.key()))
      c[i.key()] = i.value();
  return c;
}

// What Waydroid's setup chose, the section [waydroid] of waydroid.cfg: arch,
// the images' channel files (system_ota, vendor_ota; "None" for pre-installed
// images) and the installed images' build times (system_datetime,
// vendor_datetime), ...
inline QMap<QString, QString> readConfig()
{
  return readSection(workDir() + QStringLiteral("/waydroid.cfg"), QStringLiteral("waydroid"));
}

// The system image with Google apps (Waydroid's system type GAPPS). The setup
// writes the system image's channel file to waydroid.cfg ("system_ota =
// <channel>/lineage/waydroid_arm64/GAPPS.json"), and its upgrades keep
// following it.
inline bool withGoogleApps(const QMap<QString, QString> &config)
{
  return config.value(QStringLiteral("system_ota")).endsWith(QLatin1String("/GAPPS.json"));
}

}

#endif // ANDROIDSTATE_H
