QT = core gui multimedia sql

CONFIG += c++17 cmdline

CONFIG += link_pkgconfig
PKGCONFIG += gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0

LIBS += -lopencv_core -lopencv_imgproc

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
        cameramanager.cpp \
        capturer.cpp \
        databasemanager.cpp \
        gstappsrcpublisher.cpp \
        main.cpp

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target

HEADERS += \
    cameramanager.h \
    capturer.h \
    databasemanager.h \
    gstappsrcpublisher.h
