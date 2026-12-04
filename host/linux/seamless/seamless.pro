QT += core gui waylandcompositor
# Qt 6.5+ splits XdgShell into its own module; Qt 6.4 (Ubuntu 24.04) keeps it
# in waylandcompositor with the same QtWaylandCompositor headers.
qtHaveModule(waylandcompositorxdgshell): QT += waylandcompositorxdgshell

CONFIG += console c++17
CONFIG -= app_bundle

!linux: error(deskport-seamless-host is supported only on Linux)

TARGET = deskport-seamless-host

SOURCES += \
    main.cpp \
    seamlesshost.cpp \
    seamlesshost-compositor.cpp \
    seamlesshost-stream.cpp \
    seamlesshost-options.cpp \
    streamchannel.cpp \
    ownedsupervisor.cpp

HEADERS += ownedsupervisor.h seamlesshost.h seamlesshost-internal.h streamchannel.h ../../../app/seamless/seamlessstream.h

target.path = $$PREFIX/libexec
INSTALLS += target
