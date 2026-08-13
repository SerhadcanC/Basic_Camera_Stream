#ifndef GSTAPPSRCPUBLISHER_H
#define GSTAPPSRCPUBLISHER_H

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVideoFrame>

#include <gst/gst.h>
#include <gst/app/gstappsrc.h>
#include <gst/video/video.h>

class GstAppSrcPublisher : public QObject
{
    Q_OBJECT
public:
    struct Config {
        QString outputUrl;
        int width = 1280;
        int height = 720;
        int fps = 25;
        int bitrateKbps = 4000;
    };

    explicit GstAppSrcPublisher(const Config &config, QObject *parent = nullptr);
    ~GstAppSrcPublisher() override;

    static QString availableEncoder(int bitrateKbps, int fps);
    static QString escapeForPipeline(const QString &value);

    bool start();
    void stop();

public slots:
    void pushFrame(const QVideoFrame &frame);

signals:
    void connectionStateChanged(bool connected);
    void errorOccurred(const QString &message);

private:
    QString buildDescription() const;
    QString buildSink() const;
    bool applyCaps(GstCaps *caps);
    void pushBuffer(GstBuffer *buffer);
    void pushJpegFrame(const QVideoFrame &frame);
    void pushRawFrame(const QVideoFrame &frame);
    void teardown();
    void restartLater();

    void pollBus();
    void handleMessage(GstMessage *message);

    Config m_config;
    GstElement *m_pipeline = nullptr;
    GstElement *m_appsrc = nullptr;
    GstCaps *m_currentCaps = nullptr;

    bool m_connected = false;
    bool m_stopRequested = false;
    bool m_finalizeOnStop = false;

    QTimer m_busTimer;
    QTimer m_restartTimer;
};

#endif // GSTAPPSRCPUBLISHER_H
