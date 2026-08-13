#ifndef CAPTURER_H
#define CAPTURER_H

#include <QObject>
#include <QVideoFrame>
#include <QMediaPlayer>
#include <QVideoProbe>

class Capturer : public QObject
{
    Q_OBJECT
public:
    explicit Capturer(QObject *parent = nullptr);
    ~Capturer();

    bool initCamera();
    bool start(const QString &inputUrl);
    void stop();
signals:
    void frameReady(const QVideoFrame &frame);
    void rgaMappingError();

private slots:
    void updateFrame(const QVideoFrame &frame);

    void handleError(QMediaPlayer::Error error);
    void handleStateChanged(QMediaPlayer::State state);

    void resetApp();

private:
    QMediaPlayer *player = nullptr;
    QVideoProbe *vProbe = nullptr;
};

#endif // CAPTURER_H
