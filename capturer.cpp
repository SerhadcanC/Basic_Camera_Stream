#include "capturer.h"

#include <QDebug>

Capturer::Capturer(QObject *parent)
    : QObject{parent}
{}

Capturer::~Capturer() {
    stop();
}

bool Capturer::initCamera() {
    player = new QMediaPlayer(this);
    vProbe = new QVideoProbe(this);

    connect(vProbe, &QVideoProbe::videoFrameProbed, this, &Capturer::updateFrame);
    connect(this, &Capturer::rgaMappingError, this, &Capturer::resetApp);
    connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this, &Capturer::handleError);
    connect(player, &QMediaPlayer::stateChanged, this, &Capturer::handleStateChanged);

    const bool probeResult = vProbe->setSource(player);

    if (!probeResult) {
        qCritical() << "QVideoProbe could not connect QMediaPlayer!";
        return false;
    }

    qDebug() << "Camera initialized.";

    return true;
}

bool Capturer::start(const QString &inputUrl) {
    if (!player) {
        qWarning() << "Player is not exist. initCamera() function must be initialized.";
        return false;
    }

    if (inputUrl.isEmpty()) {
        qWarning() << "Input url is empty.";
        return false;
    }

    qDebug() << "Rtsp stream is opening: " << inputUrl;

    player->setMedia(QMediaContent(QUrl(inputUrl)));
    player->play();

    return true;
}

void Capturer::stop() {
    if (!player) {
        return;
    }

    if (player->state() != QMediaPlayer::StoppedState) {
        player->stop();
    }
}

void Capturer::updateFrame(const QVideoFrame &frame) {
    if (!frame.isValid()) {
        return;
    }

    qDebug()
        << "Frame received: "
        <<frame.width()
        << "x"
        << frame.height()
        << "Pixel format: "
        << frame.pixelFormat();

    emit frameReady(frame);
}

void Capturer::handleError(QMediaPlayer::Error error) {
    qCritical()
        << "QMediPlayer Error: "
        << error
        << "Description: "
        << player->errorString();
}

void Capturer::handleStateChanged(QMediaPlayer::State state) {
    switch (state) {
    case QMediaPlayer::StoppedState:
        qDebug() << "MediaPlayer state: STOPPED";
        break;

    case QMediaPlayer::PlayingState:
        qDebug() << "MediaPlayer state: PLAYING";
        break;

    case QMediaPlayer::PausedState:
        qDebug() << "MediaPlayer state: PAUSSED";
        break;
    }
}

void Capturer::resetApp() {
    qWarning() << "Capturer is reseting.";
    stop();
}