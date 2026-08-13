#ifndef CAMERAMANAGER_H
#define CAMERAMANAGER_H

#include <QObject>
#include <QImage>
#include <QVideoFrame>

#include "capturer.h"
#include "gstappsrcpublisher.h"

class CameraManager : public QObject
{
    Q_OBJECT
public:
    explicit CameraManager(QObject *parent = nullptr);
    ~CameraManager() override;

    bool start(const QString &inputUrl, const QString &outputUrl);
    void stop();

signals:
    void errorOccurred(const QString &message);

private slots:
    void onFrameReceived(const QVideoFrame &frame);

private:
    void applyOverlayNV12(unsigned char *nv12Buffer, int width, int height);

    Capturer *m_capturer = nullptr;
    GstAppSrcPublisher *m_publisher = nullptr;
};

#endif // CAMERAMANAGER_H