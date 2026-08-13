#include "cameramanager.h"

#include <opencv2/opencv.hpp>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <QDebug>

CameraManager::CameraManager(QObject *parent)
    : QObject(parent)
    , m_capturer(new Capturer(this))
{
    if (!m_capturer->initCamera()) {
        qCritical() << "CameraManager: Capturer could not linked!";
    }

    connect(m_capturer, &Capturer::frameReady, this, &CameraManager::onFrameReceived);
}

CameraManager::~CameraManager()
{
    stop();
}

bool CameraManager::start(const QString &inputUrl, const QString &outputUrl)
{
    stop();

    if (inputUrl.isEmpty() || outputUrl.isEmpty()) {
        emit errorOccurred("Input and Output url cannot be empty!");
        return false;
    }

    GstAppSrcPublisher::Config pubCfg;
    pubCfg.outputUrl = outputUrl;

    m_publisher = new GstAppSrcPublisher(pubCfg, this);

    connect(m_publisher, &GstAppSrcPublisher::errorOccurred, this, [this](const QString &msg) {
        emit errorOccurred(QString("Gstreamer error: %1").arg(msg));
    });

    if (!m_publisher->start()) {
        emit errorOccurred("Gsteamer could not started!");
        return false;
    }

    if (!m_capturer->start(inputUrl)) {
        emit errorOccurred("Capturer could not started!");
        m_publisher->stop();
        delete m_publisher;
        m_publisher = nullptr;
        return false;
    }

    qDebug() << "CameraManager: Stream and Publish established successfully.";
    return true;
}

void CameraManager::stop()
{
    if (m_capturer) {
        m_capturer->stop();
    }

    if (m_publisher) {
        m_publisher->stop();
        delete m_publisher;
        m_publisher = nullptr;
    }
}

void CameraManager::onFrameReceived(const QVideoFrame &frame)
{
    if (!frame.isValid() || !m_publisher) {
        return;
    }

    QVideoFrame writeableFrame(frame);
    if (!writeableFrame.map(QAbstractVideoBuffer::ReadWrite)) {
        return;
    }

    if (writeableFrame.pixelFormat() == QVideoFrame::Format_NV12) {
        applyOverlayNV12(writeableFrame.bits(),
                         writeableFrame.width(),
                         writeableFrame.height());
    } else {
        qWarning() << "Beklenmeyen kare formatı:" << writeableFrame.pixelFormat();
    }

    writeableFrame.unmap();
    m_publisher->pushFrame(writeableFrame);
}

void CameraManager::applyOverlayNV12(uint8_t *nv12Buffer, int width, int height)
{
    if (!nv12Buffer || width <= 0 || height <= 0) return;

    cv::Mat yPlane(height, width, CV_8UC1, nv12Buffer);
    uint8_t *uvPtr = nv12Buffer + (width * height);
    cv::Mat uvPlane(height / 2, width / 2, CV_8UC2, uvPtr);

    auto now = std::chrono::system_clock::now();
    auto in_time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << "CAM | " << std::put_time(std::localtime(&in_time_t), "%Y-%m-%d %H:%M:%S");
    std::string text = ss.str();

    int fontFace = cv::FONT_HERSHEY_SIMPLEX;
    double fontScale = std::max(0.6, height / 1080.0 * 1.0);
    int thickness = 2;
    int baseline = 0;

    cv::Size textSize = cv::getTextSize(text, fontFace, fontScale, thickness, &baseline);

    int margin = 10;
    cv::Rect textRect(20, 20, textSize.width + (margin * 2), textSize.height + (margin * 2) + baseline);
    cv::Point textOrg(20 + margin, 20 + margin + textSize.height);

    cv::rectangle(yPlane, textRect, cv::Scalar(0), cv::FILLED);
    cv::putText(yPlane, text, textOrg, fontFace, fontScale, cv::Scalar(255), thickness, cv::LINE_AA);
    cv::Rect uvRect(textRect.x / 2, textRect.y / 2, textRect.width / 2, textRect.height / 2);

    uvRect.x = std::max(0, std::min(uvRect.x, (width / 2) - uvRect.width));
    uvRect.y = std::max(0, std::min(uvRect.y, (height / 2) - uvRect.height));

    uvPlane(uvRect).setTo(cv::Scalar(128, 128));
}