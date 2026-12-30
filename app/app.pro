HEADERS += backend/inputtestprofile.h
SOURCES += gui/canvasselftest.cpp
SOURCES += gui/canvaspointer.cpp
HEADERS += gui/canvaspointer.h
HEADERS += gui/canvaskey.h
linux {
    SOURCES += gui/canvaspointer_wayland.cpp backend/relative-pointer-v1.c backend/pointer-constraints-v1.c
    HEADERS += backend/relative-pointer-v1.h backend/pointer-constraints-v1.h
}
HEADERS += streaming/video/videostatus.h
SOURCES += gui/sessionpresentation.cpp streaming/video/remotedecoder.cpp
HEADERS += gui/sessionpresentation.h streaming/video/remotedecoder.h
SOURCES += gui/sessioncanvas.cpp gui/sessioncanvas-touch.cpp gui/canvastransitioncover.cpp streaming/canvasbridge.cpp streaming/canvasbridge-input.cpp
HEADERS += gui/sessioncanvas.h gui/canvastransitioncover.h streaming/canvasbridge.h streaming/canvasbridge-internal.h streaming/session-events.h
HEADERS += streaming/video/framesource.h streaming/video/encodedframe.h streaming/video/queuedframesource.h streaming/video/frameloss.h
HEADERS += streaming/video/ffmpeg-renderers/pacer/pacingclock.h
SOURCES += streaming/input/inputrelease.cpp
HEADERS += streaming/input/inputrelease.h streaming/input/gamepadstate.h
SOURCES += backend/multisessions.cpp backend/sessionworker.cpp backend/trafficbudget.cpp
SOURCES += backend/globalshortcut.cpp
HEADERS += backend/globalshortcut.h backend/shortcutbinding.h streaming/shortcutstate.h
SOURCES += backend/shortcutrecorderinhibitor.cpp
HEADERS += backend/shortcutrecorderinhibitor.h
win32: SOURCES += backend/globalshortcut_native.cpp backend/shortcutrecorderinhibitor_windows.cpp
macx {
    OBJECTIVE_SOURCES += backend/globalshortcut_mac.mm backend/shortcutrecorderinhibitor_mac.mm
    LIBS += -framework Carbon
}
linux {
    QT += gui-private
    SOURCES += backend/globalshortcut_linux.cpp backend/shortcutrecorderinhibitor_wayland.cpp
    SOURCES += backend/keyboard-shortcuts-inhibit-v1.c
    HEADERS += backend/keyboard-shortcuts-inhibit-v1.h
}
SOURCES += backend/browsergateway.cpp backend/browsergateway-crypto.cpp backend/browsergateway-http.cpp backend/browserhost.cpp
HEADERS += backend/browsergateway.h backend/browsergateway-internal.h backend/browserhost.h
RESOURCES += browser/browser.qrc
# Browser JavaScript is delivered verbatim to WebKit/Chromium, not to QML.
QTQUICK_COMPILER_SKIPPED_RESOURCES += browser/browser.qrc
SOURCES += cli/hostcontrol.cpp cli/hostsetup.cpp cli/hostdaemon.cpp cli/connectkey.cpp cli/inviteclient.cpp cli/connectcommand.cpp
SOURCES += terminal/ttyplatform.cpp terminal/ttyprobe.cpp terminal/termrenderer.cpp terminal/terminput.cpp terminal/termkeymap.cpp terminal/termmedia.cpp terminal/termsession.cpp
SOURCES += mcp/mcpcodec.cpp mcp/mcpprotocol.cpp mcp/mcprouter.cpp mcp/mcppreview.cpp mcp/mcpsession.cpp mcp/mcpsession-input.cpp mcp/mcpcommand.cpp
SOURCES += ../third_party/qrcodegen/qrcodegen.cpp
HEADERS += ../third_party/qrcodegen/qrcodegen.hpp cli/terminalqr.h backend/pairinginvite.h
HEADERS += cli/hostcontrol.h cli/hostsetup.h cli/hostdaemon.h cli/controlclient.h cli/connectkey.h cli/inviteclient.h cli/connectcommand.h
HEADERS += terminal/ttyplatform.h terminal/termrenderer.h terminal/terminput.h terminal/termkeymap.h terminal/termmedia.h terminal/termsession.h
HEADERS += mcp/mcpprotocol.h mcp/mcprouter.h mcp/mcppreview.h mcp/mcpsession.h mcp/mcpcommand.h
unix:!macx: LIBS += -lrt
HEADERS += backend/windowframe.h backend/multisessions.h backend/sessionworker.h backend/trafficbudget.h backend/trafficaccount.h
SOURCES += backend/diagnostics.cpp
HEADERS += backend/diagnostics.h
HEADERS += backend/smalltcp.h backend/smalltcptunnel.h
linux {
    CONFIG += link_pkgconfig
    PKGCONFIG += wayland-client
    SOURCES += clipboard/waylandnative.cpp clipboard/portalnative.cpp clipboard/ext-data-control.c clipboard/wlr-data-control.c
    SOURCES += streaming/xdg-activation-v1.c
}
SOURCES += clipboard/agent.cpp clipboard/native.cpp
HEADERS += clipboard/agent.h clipboard/native.h
win32: HEADERS += clipboard/windowsnative.h
macx: OBJECTIVE_SOURCES += clipboard/macnative.mm
SOURCES += streaming/clipboardsync.cpp
HEADERS += streaming/clipboardsync.h
SOURCES += backend/clipboardchannel.cpp
HEADERS += backend/serviceconfig.h backend/clipboardchannel.h backend/clipboardprotocol.h
QT += core quick network quickcontrols2 svg widgets
SOURCES += backend/hostmanager.cpp backend/hostmanager-startup.cpp backend/hostmanager-trust.cpp backend/hostmanager-display.cpp \
    backend/hostmanager-tray.cpp backend/hostmanager-control.cpp \
    backend/hostwindowmaximizer.cpp backend/linuxtouchmapper.cpp backend/peermanager.cpp backend/peermanager-protocol.cpp backend/peermanager-session.cpp backend/peermanager-devices.cpp backend/seamlesshostmanager.cpp
HEADERS += backend/hostcaretmonitor.h backend/hostmanager.h backend/hostports.h backend/hostwindowmaximizer.h backend/linuxtouchmapper.h backend/peermanager.h backend/peermanager-link.h backend/peerstore.h
HEADERS += backend/seamlesshostmanager.h backend/sessionmode.h
SOURCES += backend/sleepmonitor.cpp
HEADERS += backend/sleepmonitor.h
linux: QT += dbus
win32 {
    SOURCES += backend/sleepmonitor_win.cpp backend/hostwindowmaximizer_win.cpp
    LIBS += -lwtsapi32
}
macx: OBJECTIVE_SOURCES += backend/sleepmonitor_mac.mm
CONFIG += c++11

unix:!macx {
    TARGET = deskport
} else {
    # On macOS, this is the name displayed in the global menu bar
    TARGET = DeskPort
}

include(../globaldefs.pri)

# Precompile QML files to avoid writing qmlcache on portable versions.
# Since this binds the app against the Qt runtime version, we will only
# do this for Windows and Mac (when disable-prebuilts is not defined),
# since they always ship with the matching build of the Qt runtime.
!disable-prebuilts {
    win32|macx {
        CONFIG(release, debug|release) {
            CONFIG += qtquickcompiler
        }
    }
}

TEMPLATE = app

# The following define makes your compiler emit warnings if you use
# any feature of Qt which has been marked as deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if you use deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

win32-g++|win32-clang-g++ {
    # MinGW-w64 (GCC x64 cross or MSYS2 CLANGARM64 native) build: dependencies
    # come from a local prefix instead of the MSVC prebuilts in libs/windows.
    DESKPORT_WIN_PREFIX = $$(DESKPORT_WIN_PREFIX)
    isEmpty(DESKPORT_WIN_PREFIX): error(DESKPORT_WIN_PREFIX must point at the static dependency prefix)

    INCLUDEPATH += $$DESKPORT_WIN_PREFIX/include
    # SDL2/SDL2_ttf install their headers into an SDL2 subdirectory; the MSVC
    # prebuilts put them at the top level.
    INCLUDEPATH += $$DESKPORT_WIN_PREFIX/include/SDL2
    INCLUDEPATH += $$DESKPORT_WIN_PREFIX/include/opus
    LIBS += -L$$DESKPORT_WIN_PREFIX/lib
    LIBS += -lws2_32 -lwinmm -ldxva2 -lole32 -lgdi32 -luser32 -ld3d9 -ldwmapi -ldbghelp

    # Work around a conflict with math.h inclusion between SDL and Qt 6
    DEFINES += _USE_MATH_DEFINES
}
win32:!win32-g++:!win32-clang-g++ {
    contains(QT_ARCH, i386) {
        LIBS += -L$$PWD/../libs/windows/lib/x86
        INCLUDEPATH += $$PWD/../libs/windows/include/x86
    }
    contains(QT_ARCH, x86_64) {
        LIBS += -L$$PWD/../libs/windows/lib/x64
        INCLUDEPATH += $$PWD/../libs/windows/include/x64
    }
    contains(QT_ARCH, arm64) {
        LIBS += -L$$PWD/../libs/windows/lib/arm64
        INCLUDEPATH += $$PWD/../libs/windows/include/arm64
    }

    INCLUDEPATH += $$PWD/../libs/windows/include
    LIBS += ws2_32.lib winmm.lib dxva2.lib ole32.lib gdi32.lib user32.lib d3d9.lib dwmapi.lib dbghelp.lib

    # Work around a conflict with math.h inclusion between SDL and Qt 6
    DEFINES += _USE_MATH_DEFINES
}
macx:!disable-prebuilts {
    INCLUDEPATH += $$PWD/../libs/mac/include
    INCLUDEPATH += $$PWD/../libs/mac/Frameworks/SDL2.framework/Versions/A/Headers
    INCLUDEPATH += $$PWD/../libs/mac/Frameworks/SDL2_ttf.framework/Versions/A/Headers
    LIBS += -L$$PWD/../libs/mac/lib -F$$PWD/../libs/mac/Frameworks

    # QMake doesn't handle framework-style includes correctly on its own
    QMAKE_CFLAGS += -F$$PWD/../libs/mac/Frameworks
    QMAKE_CXXFLAGS += -F$$PWD/../libs/mac/Frameworks
    QMAKE_OBJECTIVE_CFLAGS += -F$$PWD/../libs/mac/Frameworks
}

unix:if(!macx|disable-prebuilts) {
    CONFIG += link_pkgconfig
    PKGCONFIG += openssl sdl2 SDL2_ttf opus

    !disable-ffmpeg {
        packagesExist(libavcodec) {
            PKGCONFIG += libavcodec libavutil libswscale
            CONFIG += ffmpeg

            !disable-libva {
                packagesExist(libva) {
                    !disable-x11 {
                        packagesExist(libva-x11) {
                            CONFIG += libva-x11
                        }
                    }
                    !disable-wayland {
                        packagesExist(libva-wayland) {
                            CONFIG += libva-wayland
                        }
                    }
                    !disable-libdrm {
                        packagesExist(libva-drm) {
                            CONFIG += libva-drm
                        }
                    }
                    CONFIG += libva
                }
            }

            !disable-libvdpau {
                packagesExist(vdpau) {
                    CONFIG += libvdpau
                }
            }

            !disable-mmal {
                packagesExist(mmal) {
                    PKGCONFIG += mmal
                    CONFIG += mmal
                }
            }

            !disable-libdrm {
                packagesExist(libdrm) {
                    PKGCONFIG += libdrm
                    CONFIG += libdrm
                }
            }

            !disable-cuda {
                packagesExist(ffnvcodec) {
                    PKGCONFIG += ffnvcodec
                    CONFIG += cuda
                }
            }

            !disable-libplacebo {
                packagesExist(libplacebo) {
                    PKGCONFIG += libplacebo
                    CONFIG += libplacebo
                }
            }
        }

        !disable-wayland {
            packagesExist(wayland-client) {
                CONFIG += wayland
                PKGCONFIG += wayland-client
            }
        }

        !disable-x11 {
            packagesExist(x11) {
                DEFINES += HAS_X11
                PKGCONFIG += x11
            }
        }
    }
}
win32-g++|win32-clang-g++ {
    LIBS += -lSDL2_ttf -lSDL2 -lfreetype -lavformat -lavcodec -lswscale -lavutil -lopus -lssl -lcrypto
    LIBS += -ldxgi -ld3d11 -lz -lbcrypt -lcrypt32 -lsetupapi -limm32 -lversion -loleaut32 -luuid
    CONFIG += ffmpeg

    # libplacebo is optional here: shared import library on MSYS2 CLANGARM64,
    # or static prefix on MinGW x64 cross-builds.
    win32-clang-g++:exists($$DESKPORT_WIN_PREFIX/lib/libplacebo.dll.a) {
        LIBS += -lplacebo
        CONFIG += libplacebo
    } else:exists($$DESKPORT_WIN_PREFIX/lib/libplacebo.a) {
        LIBS += -lplacebo -lglslang-default-resource-limits -lglslang -lMachineIndependent -lGenericCodeGen -lOSDependent -lSPIRV -lshlwapi
        # Without PL_STATIC libplacebo's headers declare the API as dllimport.
        DEFINES += PL_STATIC
        CONFIG += libplacebo
    }
}
win32:!win32-g++:!win32-clang-g++ {
    LIBS += -llibssl -llibcrypto -lSDL2 -lSDL2_ttf -lavcodec -lavutil -lswscale -lopus -ldxgi -ld3d11 -llibplacebo
    CONFIG += ffmpeg libplacebo
}
win32-g++|win32-clang-g++ {
    !winrt {
        CONFIG += soundio
    }
}
win32:!win32-g++:!win32-clang-g++:!winrt {
    CONFIG += soundio discord-rpc
}
macx {
    !disable-prebuilts {
        LIBS += -lssl.3 -lcrypto.3 -lavcodec.61 -lavutil.59 -lswscale.8 -lopus -framework SDL2 -framework SDL2_ttf
        CONFIG += discord-rpc
    }

    LIBS += -lobjc -framework VideoToolbox -framework AVFoundation -framework CoreVideo -framework CoreGraphics -framework CoreMedia -framework AppKit -framework Metal -framework QuartzCore

    # For libsoundio
    LIBS += -framework CoreAudio -framework AudioUnit

    CONFIG += ffmpeg soundio
}

SOURCES += \
    backend/nvaddress.cpp \
    backend/nvapp.cpp \
    cli/pair.cpp \
    main.cpp \
    applogging.cpp \
    appmodes.cpp \
    appbootstrap.cpp \
    backend/computerseeker.cpp \
    backend/identitymanager.cpp \
    backend/nvcomputer.cpp \
    backend/nvhttp.cpp \
    backend/nvpairingmanager.cpp \
    backend/computermanager.cpp \
    backend/boxartmanager.cpp \
    backend/richpresencemanager.cpp \
    cli/commandlineparser.cpp \
    cli/streamcommandlineparser.cpp \
    cli/listapps.cpp \
    cli/quitstream.cpp \
    cli/startstream.cpp \
    settings/compatfetcher.cpp \
    settings/mappingfetcher.cpp \
    settings/streamingpreferences.cpp \
    streaming/input/abstouch.cpp \
    streaming/input/gamepad.cpp \
    streaming/input/input.cpp \
    streaming/input/input-session.cpp \
    streaming/input/keyboard.cpp \
    streaming/input/mouse.cpp \
    streaming/input/reltouch.cpp \
    streaming/session.cpp \
    streaming/session-callbacks.cpp \
    streaming/session-decoder.cpp \
    streaming/session-window.cpp \
    streaming/session-adaptive.cpp \
    streaming/session-continuity.cpp \
    streaming/audio/audio.cpp \
    streaming/audio/renderers/sdlaud.cpp \
    gui/computermodel.cpp \
    gui/manual.cpp \
    gui/hostlayout.cpp \
    gui/appmodel.cpp \
    streaming/streamutils.cpp \
    backend/autoupdatechecker.cpp \
    path.cpp \
    settings/mappingmanager.cpp \
    gui/sdlgamepadkeynavigation.cpp \
    streaming/video/overlaymanager.cpp \
    backend/systemproperties.cpp \
    wm.cpp

HEADERS += \
    backend/nvaddress.h \
    backend/nvapp.h \
    cli/pair.h \
    settings/compatfetcher.h \
    settings/mappingfetcher.h \
    applogging.h \
    appmodes.h \
    appbootstrap.h \
    utils.h \
    backend/computerseeker.h \
    backend/identitymanager.h \
    backend/opensslproviders.h \
    backend/nvcomputer.h \
    backend/nvhttp.h \
    backend/nvpairingmanager.h \
    backend/computermanager.h \
    backend/boxartmanager.h \
    backend/richpresencemanager.h \
    cli/commandlineparser.h \
    cli/commandlineparser-internal.h \
    cli/listapps.h \
    cli/quitstream.h \
    cli/startstream.h \
    settings/streamingpreferences.h \
    streaming/input/input.h \
    streaming/input/localtextinput.h \
    streaming/videoformats.h \
    streaming/sessionrecovery.h \
    streaming/session.h \
    streaming/audio/renderers/renderer.h \
    streaming/audio/renderers/sdl.h \
    gui/computermodel.h \
    gui/manual.h \
    gui/hostlayout.h \
    backend/hostalias.h \
    gui/appmodel.h \
    streaming/video/decoder.h \
    streaming/streamutils.h \
    backend/autoupdatechecker.h \
    path.h \
    settings/mappingmanager.h \
    gui/sdlgamepadkeynavigation.h \
    streaming/video/overlaymanager.h \
    backend/systemproperties.h

# Platform-specific renderers and decoders
ffmpeg {
    message(FFmpeg decoder selected)

    DEFINES += HAVE_FFMPEG
    SOURCES += \
        streaming/video/ffmpeg.cpp \
        streaming/video/ffmpeg-renderers/genhwaccel.cpp \
        streaming/video/ffmpeg-renderers/sdlvid.cpp \
        streaming/video/ffmpeg-renderers/swframemapper.cpp \
        streaming/video/ffmpeg-renderers/pacer/pacer.cpp

    HEADERS += \
        streaming/video/ffmpeg.h \
        streaming/video/ffmpeg_compat.h \
        streaming/video/h264-sps.h \
        streaming/video/ffmpeg-renderers/renderer.h \
        streaming/video/ffmpeg-renderers/genhwaccel.h \
        streaming/video/ffmpeg-renderers/sdlvid.h \
        streaming/video/ffmpeg-renderers/swframemapper.h \
        streaming/video/ffmpeg-renderers/pacer/pacer.h
}
libva {
    message(VAAPI renderer selected)

    PKGCONFIG += libva
    DEFINES += HAVE_LIBVA
    SOURCES += streaming/video/ffmpeg-renderers/vaapi.cpp
    HEADERS += streaming/video/ffmpeg-renderers/vaapi.h
}
libva-x11 {
    message(VAAPI X11 support enabled)

    PKGCONFIG += libva-x11
    DEFINES += HAVE_LIBVA_X11
}
libva-wayland {
    message(VAAPI Wayland support enabled)

    PKGCONFIG += libva-wayland
    DEFINES += HAVE_LIBVA_WAYLAND
}
libva-drm {
    message(VAAPI DRM support enabled)

    PKGCONFIG += libva-drm
    DEFINES += HAVE_LIBVA_DRM
}
libvdpau {
    message(VDPAU renderer selected)

    DEFINES += HAVE_LIBVDPAU
    SOURCES += streaming/video/ffmpeg-renderers/vdpau.cpp
    HEADERS += streaming/video/ffmpeg-renderers/vdpau.h
}
mmal {
    message(MMAL renderer selected)

    DEFINES += HAVE_MMAL
    SOURCES += streaming/video/ffmpeg-renderers/mmal.cpp
    HEADERS += streaming/video/ffmpeg-renderers/mmal.h

    # We suppress EGL usage when MMAL is available because MMAL has
    # significantly better performance than EGL on the Pi. Setting
    # this option allows EGL usage even if built with MMAL support.
    #
    # It is highly recommended to also build with 'gpuslow' to avoid
    # EGL being preferred if direct DRM rendering is available.
    allow-egl-with-mmal {
        message(Allowing EGL usage with MMAL enabled)

        DEFINES += ALLOW_EGL_WITH_MMAL
    }
}
libdrm {
    message(DRM renderer selected)

    DEFINES += HAVE_DRM
    SOURCES += streaming/video/ffmpeg-renderers/drm.cpp
    HEADERS += streaming/video/ffmpeg-renderers/drm.h

    linux {
        message(Master hooks enabled)
        SOURCES += masterhook.c masterhook_internal.c
        LIBS += -ldl
    }
}
cuda {
    message(CUDA support enabled)

    DEFINES += HAVE_CUDA
    SOURCES += streaming/video/ffmpeg-renderers/cuda.cpp
    HEADERS += streaming/video/ffmpeg-renderers/cuda.h

    # ffnvcodec uses libdl in cuda_load_functions()/cuda_free_functions()
    LIBS += -ldl
}
libplacebo {
    message(Vulkan support enabled via libplacebo)

    DEFINES += HAVE_LIBPLACEBO_VULKAN
    SOURCES += \
        streaming/video/ffmpeg-renderers/plvk.cpp \
        streaming/video/ffmpeg-renderers/plvk_c.c
    HEADERS += \
        streaming/video/ffmpeg-renderers/plvk.h \
        streaming/video/ffmpeg-renderers/plvk_color.h \
        streaming/video/ffmpeg-renderers/plvk_vulkan_compat.h
}
config_EGL {
    message(EGL renderer selected)

    CONFIG += egl
    DEFINES += HAVE_EGL
    SOURCES += \
        streaming/video/ffmpeg-renderers/eglvid.cpp \
        streaming/video/ffmpeg-renderers/egl_extensions.cpp \
        streaming/video/ffmpeg-renderers/eglimagefactory.cpp
    HEADERS += \
        streaming/video/ffmpeg-renderers/eglvid.h \
        streaming/video/ffmpeg-renderers/eglimagefactory.h
}
config_SL {
    message(Steam Link build configuration selected)

    DEFINES += EMBEDDED_BUILD STEAM_LINK HAVE_SLVIDEO HAVE_SLAUDIO
    LIBS += -lSLVideo -lSLAudio

    SOURCES += \
        streaming/video/slvid.cpp \
        streaming/audio/renderers/slaud.cpp
    HEADERS += \
        streaming/video/slvid.h \
        streaming/audio/renderers/slaud.h
}
win32 {
    LIBS += -lpsapi
    HEADERS += streaming/video/ffmpeg-renderers/dxutil.h
}
HEADERS += backend/processmemory.h
win32:!winrt {
    message(DXVA2 and D3D11VA renderers selected)

    SOURCES += \
        streaming/video/ffmpeg-renderers/dxva2.cpp \
        streaming/video/ffmpeg-renderers/d3d11va.cpp \
        streaming/video/ffmpeg-renderers/pacer/dxvsyncsource.cpp

    HEADERS += \
        streaming/video/ffmpeg-renderers/dxva2.h \
        streaming/video/ffmpeg-renderers/d3d11va.h \
        streaming/video/ffmpeg-renderers/pacer/dxvsyncsource.h
}
macx {
    message(VideoToolbox renderer selected)

    SOURCES += \
        streaming/video/ffmpeg-renderers/vt-hardware.c \
        streaming/video/ffmpeg-renderers/vt_base.mm \
        streaming/video/ffmpeg-renderers/vt_avsamplelayer.mm \
        streaming/video/ffmpeg-renderers/vt_metal.mm

    HEADERS += \
        streaming/video/ffmpeg-renderers/vt.h \
        streaming/video/ffmpeg-renderers/vt-hardware.h
}
soundio {
    message(libsoundio audio renderer selected)

    DEFINES += HAVE_SOUNDIO SOUNDIO_STATIC_LIBRARY
    SOURCES += streaming/audio/renderers/soundioaudiorenderer.cpp
    HEADERS += streaming/audio/renderers/soundioaudiorenderer.h
}
discord-rpc {
    message(Discord integration enabled)

    LIBS += -ldiscord-rpc
    DEFINES += HAVE_DISCORD
}
embedded {
    message(Embedded build)

    DEFINES += EMBEDDED_BUILD
}
glslow {
    message(GL slow build)

    DEFINES += GL_IS_SLOW
}
vkslow {
    message(Vulkan slow build)

    DEFINES += VULKAN_IS_SLOW
}
gpuslow {
    message(GPU slow build)

    DEFINES += GL_IS_SLOW VULKAN_IS_SLOW
}
wayland {
    message(Wayland extensions enabled)

    DEFINES += HAS_WAYLAND
    SOURCES += streaming/video/ffmpeg-renderers/pacer/waylandvsyncsource.cpp
    HEADERS += streaming/video/ffmpeg-renderers/pacer/waylandvsyncsource.h
}

RESOURCES += \
    resources.qrc \
    qml.qrc

TRANSLATIONS += \
    languages/qml_ar.ts \
    languages/qml_bo.ts \
    languages/qml_id.ts \
    languages/qml_ms.ts \
    languages/qml_zh_CN.ts \
    languages/qml_de.ts \
    languages/qml_fr.ts \
    languages/qml_nb_NO.ts \
    languages/qml_ru.ts \
    languages/qml_es.ts \
    languages/qml_ja.ts \
    languages/qml_vi.ts \
    languages/qml_th.ts \
    languages/qml_ko.ts \
    languages/qml_hu.ts \
    languages/qml_nl.ts \
    languages/qml_sv.ts \
    languages/qml_tr.ts \
    languages/qml_uk.ts \
    languages/qml_zh_TW.ts \
    languages/qml_el.ts \
    languages/qml_hi.ts \
    languages/qml_it.ts \
    languages/qml_pt.ts \
    languages/qml_pt_BR.ts \
    languages/qml_pl.ts \
    languages/qml_cs.ts \
    languages/qml_he.ts \
    languages/qml_ckb.ts \
    languages/qml_lt.ts \
    languages/qml_et.ts

# Compile catalogs into the build tree and let qmake generate their resource
# collection there. Resource aliases remain :/languages/qml_<locale>.qm.
qtPrepareTool(DESKPORT_LRELEASE, lrelease)
# Split Qt packages (including Nix) put linguist tools outside QT_HOST_BINS.
!exists($$DESKPORT_LRELEASE): DESKPORT_LRELEASE = lrelease
DESKPORT_TRANSLATION_DIR = $$OUT_PWD/translations
!mkpath($$DESKPORT_TRANSLATION_DIR): error(Could not create translation build directory)
deskport_translations.prefix = /languages
deskport_translations.base = $$DESKPORT_TRANSLATION_DIR
for(catalog, TRANSLATIONS) {
    catalog_name = $$basename(catalog)
    compiled_name = $$replace(catalog_name, \\.ts$, .qm)
    compiled_catalog = $$DESKPORT_TRANSLATION_DIR/$$compiled_name
    !system($$DESKPORT_LRELEASE -silent $$shell_quote($$PWD/$$catalog) -qm $$shell_quote($$compiled_catalog)): error(Could not compile translation $$catalog)
    # pt_BR is retained for translation tooling but was never shipped in qrc.
    !equals(catalog_name, qml_pt_BR.ts): deskport_translations.files += $$compiled_catalog
}
RESOURCES += deskport_translations

# Additional import path used to resolve QML modules in Qt Creator's code model
QML_IMPORT_PATH =

# Additional import path used to resolve QML modules just for Qt Quick Designer
QML_DESIGNER_IMPORT_PATH =

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../moonlight-common-c/release/ -lmoonlight-common-c
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../moonlight-common-c/debug/ -lmoonlight-common-c
else:unix: LIBS += -L$$OUT_PWD/../moonlight-common-c/ -lmoonlight-common-c

INCLUDEPATH += $$PWD/../moonlight-common-c/moonlight-common-c/src
DEPENDPATH += $$PWD/../moonlight-common-c/moonlight-common-c/src

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../qmdnsengine/release/ -lqmdnsengine
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../qmdnsengine/debug/ -lqmdnsengine
else:unix: LIBS += -L$$OUT_PWD/../qmdnsengine/ -lqmdnsengine

INCLUDEPATH += $$PWD/../qmdnsengine/qmdnsengine/src/include $$PWD/../qmdnsengine
DEPENDPATH += $$PWD/../qmdnsengine/qmdnsengine/src/include $$PWD/../qmdnsengine

soundio {
    win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../soundio/release/ -lsoundio
    else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../soundio/debug/ -lsoundio
    else:unix: LIBS += -L$$OUT_PWD/../soundio/ -lsoundio

    INCLUDEPATH += $$PWD/../soundio/libsoundio
    DEPENDPATH += $$PWD/../soundio/libsoundio
}

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../h264bitstream/release/ -lh264bitstream
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../h264bitstream/debug/ -lh264bitstream
else:unix: LIBS += -L$$OUT_PWD/../h264bitstream/ -lh264bitstream

INCLUDEPATH += $$PWD/../h264bitstream/h264bitstream
DEPENDPATH += $$PWD/../h264bitstream/h264bitstream

# AntiHooking needs Microsoft Detours, which is MSVC-only and is not part of
# the MinGW cross build. HAVE_ANTIHOOKING gates its use in main.cpp.
!winrt:!win32-g++:!win32-clang-g++ {
    DEFINES += HAVE_ANTIHOOKING
    win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../AntiHooking/release/ -lAntiHooking
    else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../AntiHooking/debug/ -lAntiHooking

    INCLUDEPATH += $$PWD/../AntiHooking
    DEPENDPATH += $$PWD/../AntiHooking
}

unix:!macx: {
    isEmpty(PREFIX) {
        PREFIX = /usr/local
    }
    isEmpty(BINDIR) {
        BINDIR = bin
    }
    isEmpty(DATADIR) {
        DATADIR = share
    }

    target.path = $$PREFIX/$$BINDIR/

    desktop.files = deploy/linux/io.github.keithxc.DeskPort.desktop
    desktop.path = $$PREFIX/$$DATADIR/applications/

    icons.files = res/deskport.svg
    icons.path = $$PREFIX/$$DATADIR/icons/hicolor/scalable/apps/

    appstream.files = deploy/linux/io.github.keithxc.DeskPort.appdata.xml
    appstream.path = $$PREFIX/$$DATADIR/metainfo/

    INSTALLS += target desktop icons appstream
    shortcut_protocol_notice.files = $$PWD/backend/keyboard-shortcuts-inhibit-v1.LICENSE.txt $$PWD/backend/pointer-protocols.LICENSE.txt $$PWD/res/ui/LUCIDE-LICENSE.txt
    shortcut_protocol_notice.path = $$PREFIX/$$DATADIR/doc/deskport/licenses/
    INSTALLS += shortcut_protocol_notice
    APP_ICON_SIZES = 16 32 48 64 128 256 512
    for(icon_size, APP_ICON_SIZES) {
        icon_target = icon_$${icon_size}
        eval($${icon_target}.files = res/icons/$${icon_size}/deskport.png)
        eval($${icon_target}.path = $$PREFIX/$$DATADIR/icons/hicolor/$${icon_size}x$${icon_size}/apps/)
        INSTALLS += $$icon_target
    }
}
win32 {
    # Generated with the other platform icons from res/deskport.svg.
    RC_ICONS = deskport.ico
    QMAKE_TARGET_COMPANY = DeskPort contributors
    QMAKE_TARGET_DESCRIPTION = DeskPort Remote Desktop Client
    QMAKE_TARGET_PRODUCT = DeskPort

    !win32-g++:!win32-clang-g++ {
        CONFIG -= embed_manifest_exe
        QMAKE_LFLAGS += /MANIFEST:embed /MANIFESTINPUT:$${PWD}/Moonlight.exe.manifest
    }
    win32-g++|win32-clang-g++ {
        # windres embeds the same manifest through the generated resource file.
        QMAKE_MANIFEST = $${PWD}/Moonlight.exe.manifest
    }
}
macx {
    # Create Info.plist in object dir with the correct version string
    DISPLAY_VERSION = $$cat(version.txt)
    BUNDLE_VERSION = $$section(DISPLAY_VERSION, -, 0, 0)
    system(sed -e 's/NUMERIC_VERSION/$$BUNDLE_VERSION/g' -e 's/DISPLAY_VERSION/$$DISPLAY_VERSION/g' $$PWD/Info.plist > $$OUT_PWD/Info.plist)|error("Cannot generate Info.plist")

    QMAKE_INFO_PLIST = $$OUT_PWD/Info.plist

    APP_BUNDLE_RESOURCES.files = deskport.icns
    APP_BUNDLE_RESOURCES.path = Contents/Resources

    APP_BUNDLE_PLIST.files = $$OUT_PWD/Info.plist
    APP_BUNDLE_PLIST.path = Contents

    QMAKE_BUNDLE_DATA += APP_BUNDLE_RESOURCES APP_BUNDLE_PLIST

    # Compile native default/dark/clear materials; Qt must not flatten this icon.
    APP_ICON_OUTPUT = $$OUT_PWD/app-icon
    app_icon.target = app-icon/Assets.car
    app_icon.depends = $$PWD/AppIcon.icon/icon.json $$files($$PWD/AppIcon.icon/Assets/*.svg) $$PWD/../scripts/compile-macos-icon.sh
    app_icon.commands = bash $$shell_quote($$PWD/../scripts/compile-macos-icon.sh) $$shell_quote($$APP_ICON_OUTPUT)
    QMAKE_EXTRA_TARGETS += app_icon
    PRE_TARGETDEPS += $$app_icon.target
    APP_BUNDLE_NATIVE_ICON.files = $$APP_ICON_OUTPUT/Assets.car
    APP_BUNDLE_NATIVE_ICON.path = Contents/Resources
    QMAKE_BUNDLE_DATA += APP_BUNDLE_NATIVE_ICON

    !disable-prebuilts {
        APP_BUNDLE_FRAMEWORKS.files = $$files(../libs/mac/Frameworks/*.framework, true) $$files(../libs/mac/lib/*.dylib, true)
        APP_BUNDLE_FRAMEWORKS.path = Contents/Frameworks

        QMAKE_BUNDLE_DATA += APP_BUNDLE_FRAMEWORKS

        QMAKE_RPATHDIR += @executable_path/../Frameworks
    }
}

VERSION = "$$cat(version.txt)"
# Windows resources need a numeric version; a pre-release keeps its full name in VERSION_STR.
win32: VERSION = $$section(VERSION, -, 0, 0)
# Carry the version in a generated header rather than a DEFINE. A DEFINE only
# lives in the Makefile, so an incremental build after a version bump leaves
# every already-compiled object on the old string (0.1.5 shipped a binary that
# still reported 0.1.4). qmake's write_file() leaves the file untouched when the
# contents match, so this costs a rebuild only when the version really changes.
VERSION_HEADER_CONTENTS = \
    "$${LITERAL_HASH}pragma once" \
    "$${LITERAL_HASH}define VERSION_STR \"$$cat(version.txt)\""
write_file($$OUT_PWD/version.h, VERSION_HEADER_CONTENTS)|error("Cannot generate version.h")
INCLUDEPATH += $$OUT_PWD
HEADERS += $$OUT_PWD/version.h

macx {
    OBJECTIVE_SOURCES += backend/macpermissions.mm backend/macdock.mm backend/macclipboard.mm backend/macunattended.mm backend/mactitlebar.mm backend/hostwindowmaximizer_mac.mm
    HEADERS += backend/macdock.h backend/macclipboard.h backend/macunattended.h backend/mactitlebar.h
    LIBS += -framework AVFoundation -framework ApplicationServices -framework AppKit -framework ServiceManagement
}

SOURCES += backend/adaptivedisplay.cpp backend/tailscalemanager.cpp
HEADERS += backend/adaptivedisplay.h backend/tailscalemanager.h

TSNETKIT_PREFIX = $$(TSNETKIT_PREFIX)
!isEmpty(TSNETKIT_PREFIX):exists($$TSNETKIT_PREFIX/include/tsnetkit_api.h) {
    DEFINES += DESKPORT_ENABLE_TSNETKIT
    INCLUDEPATH += $$TSNETKIT_PREFIX/include $$TSNETKIT_PREFIX/share/tsnetkit/bindings/qt
    SOURCES += $$TSNETKIT_PREFIX/share/tsnetkit/bindings/qt/TSNetController.cpp
    HEADERS += $$TSNETKIT_PREFIX/share/tsnetkit/bindings/qt/TSNetController.h
    unix:!macx {
        DEFINES += TSNETKIT_STATIC
        LIBS += $$TSNETKIT_PREFIX/lib/libtsnetkit.a -lpthread
    }
    macx {
        DEFINES += TSNETKIT_STATIC
        LIBS += $$TSNETKIT_PREFIX/lib/libtsnetkit.a -lresolv -framework Security -framework CoreFoundation -framework SystemConfiguration
    }
}
HEADERS += backend/sessiongraph.h

HEADERS += backend/streambudget.h
HEADERS += backend/workspaceresolution.h backend/sessionwindowstate.h streaming/sessionlifetime.h streaming/resizesettler.h streaming/resumewatchdog.h streaming/streamsnapshot.h

SOURCES += streaming/transitionwindow.cpp
HEADERS += streaming/transitionwindow.h

SOURCES += streaming/waylandloading.cpp
HEADERS += streaming/waylandloading.h
SOURCES += streaming/windowactivation.cpp
HEADERS += streaming/windowactivation.h

SOURCES += streaming/windowvisibility.cpp
HEADERS += streaming/windowvisibility.h streaming/vieweractivity.h streaming/input/inputtimergate.h
macx: OBJECTIVE_SOURCES += streaming/windowvisibility_mac.mm
