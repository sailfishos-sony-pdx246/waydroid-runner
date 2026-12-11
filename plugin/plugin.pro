# QML plugin of Settings > Apps > Waydroid (settings/WaydroidSettings.qml):
# whether Android is set up, its update and its removal, and whether its
# apps can have windows of their own. The spec builds and
# installs it after the app.

TEMPLATE = lib
TARGET = waydroidrunnerplugin
CONFIG += qt plugin hide_symbols
QT = core qml dbus network

# appwindows.cpp: whether the compositor offers alien_manager
CONFIG += link_pkgconfig
PKGCONFIG += wayland-client

INCLUDEPATH += ../src

SOURCES += \
    plugin.cpp \
    android.cpp \
    ../src/appwindows.cpp

HEADERS += \
    android.h \
    ../src/androidstate.h \
    ../src/appwindows.h

target.path = $$[QT_INSTALL_QML]/org/sailfishosopen/waydroidrunner
qmldir.files = qmldir
qmldir.path = $$target.path
INSTALLS += target qmldir
