#include "gstappsrcpublisher.h"

#include <QImage>
#include <QUrl>
#include <QDebug>

namespace {
struct EncoderCandidate {
    const char *factory;
    const char *params;
};

const EncoderCandidate kEncoderCandidates[] = {
    { "mpph264enc",   "bps=@BPS@ gop=@GOP@" },
    { "x264enc",      "tune=zerolatency speed-preset=ultrafast bitrate=@KBPS@ key-int-max=@GOP@" },
    { "v4l2h264enc",  "extra-controls=\"controls,video_bitrate=@BPS@\"" },
    { "nvh264enc",    "preset=low-latency-hq bitrate=@KBPS@ gop-size=@GOP@" },
    { "vah264enc",    "bitrate=@KBPS@ key-int-max=@GOP@" },
    { "vaapih264enc", "bitrate=@KBPS@ keyframe-period=@GOP@" },
    { "openh264enc",  "bitrate=@BPS@ complexity=low" },
    };

GstVideoFormat toGstVideoFormat(QVideoFrame::PixelFormat format) {
    switch (format) {
    case QVideoFrame::Format_RGB32:    return GST_VIDEO_FORMAT_BGRx;
    case QVideoFrame::Format_ARGB32:   return GST_VIDEO_FORMAT_BGRA;
    case QVideoFrame::Format_RGB24:    return GST_VIDEO_FORMAT_RGB;
    case QVideoFrame::Format_YUYV:     return GST_VIDEO_FORMAT_YUY2;
    case QVideoFrame::Format_UYVY:     return GST_VIDEO_FORMAT_UYVY;
    case QVideoFrame::Format_NV12:     return GST_VIDEO_FORMAT_NV12;
    case QVideoFrame::Format_NV21:     return GST_VIDEO_FORMAT_NV21;
    case QVideoFrame::Format_YUV420P:  return GST_VIDEO_FORMAT_I420;
    case QVideoFrame::Format_YUV422P:  return GST_VIDEO_FORMAT_Y42B;
    case QVideoFrame::Format_YV12:     return GST_VIDEO_FORMAT_YV12;
    case QVideoFrame::Format_Y8:       return GST_VIDEO_FORMAT_GRAY8;
    case QVideoFrame::Format_Y16:      return GST_VIDEO_FORMAT_GRAY16_LE;
    default:                           return GST_VIDEO_FORMAT_UNKNOWN;
    }
}

QImage toRgbImage(const QVideoFrame &frame) {
    QVideoFrame source = frame;
    if (!source.map(QAbstractVideoBuffer::ReadOnly)) {
        return QImage();
    }

    QImage image;
    const QImage::Format imageFormat = QVideoFrame::imageFormatFromPixelFormat(source.pixelFormat());
    if (imageFormat != QImage::Format_Invalid) {
        image = QImage(source.bits(), source.width(), source.height(), source.bytesPerLine(), imageFormat).copy();
    }

    source.unmap();

    if (!image.isNull() && image.format() != QImage::Format_RGB888) {
        image = image.convertToFormat(QImage::Format_RGB888);
    }
    return image;
}

int planeHeight(const GstVideoInfo *info, guint plane) {
    const GstVideoFormatInfo *formatInfo = info->finfo;
    int height = 0;

    for (guint component = 0; component < GST_VIDEO_FORMAT_INFO_N_COMPONENTS(formatInfo); ++component) {
        if (GST_VIDEO_FORMAT_INFO_PLANE(formatInfo, component) == plane) {
            height = qMax(height, GST_VIDEO_INFO_COMP_HEIGHT(info, component));
        }
    }

    return height > 0 ? height : GST_VIDEO_INFO_HEIGHT(info);
}

}

GstAppSrcPublisher::GstAppSrcPublisher(const Config &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
{
    m_busTimer.setInterval(100);
    connect(&m_busTimer, &QTimer::timeout, this, &GstAppSrcPublisher::pollBus);

    m_restartTimer.setSingleShot(true);
    m_restartTimer.setInterval(2000);
    connect(&m_restartTimer, &QTimer::timeout, this, [this] {
        if (!m_stopRequested) {
            start();
        }
    });
}

GstAppSrcPublisher::~GstAppSrcPublisher() {
    m_busTimer.blockSignals(true);
    m_restartTimer.blockSignals(true);
    stop();
}

QString GstAppSrcPublisher::escapeForPipeline(const QString &value) {
    QString escaped = value;
    escaped.replace('\\', "\\\\");
    escaped.replace('"', "\\\"");
    return escaped;
}

QString GstAppSrcPublisher::availableEncoder(int bitrateKbps, int fps) {
    const int bitsPerSecond = bitrateKbps * 1000;
    const int gopSize = fps * 2;

    for (const EncoderCandidate &candidate : kEncoderCandidates) {
        GstElementFactory *factory = gst_element_factory_find(candidate.factory);
        if (!factory) {
            continue;
        }
        gst_object_unref(factory);

        QString params = QString::fromLatin1(candidate.params);
        params.replace("@BPS@", QString::number(bitsPerSecond));
        params.replace("@KBPS@", QString::number(bitrateKbps));
        params.replace("@GOP@", QString::number(gopSize));

        QString encoderStr = QString::fromLatin1(candidate.factory) + QLatin1Char(' ') + params;

        if (QString::fromLatin1(candidate.factory) == "mpph264enc") {
            return "video/x-raw,format=NV12 ! " + encoderStr;
        }
        return encoderStr;
    }
    return QString();
}

QString GstAppSrcPublisher::buildSink() const {
    if (m_config.outputUrl.isEmpty()) {
        return QStringLiteral("fakesink sync=false");
    }

    if (m_config.outputUrl.startsWith("rtsp://")) {
        return QString("rtspclientsink location=\"%1\" protocols=tcp").arg(escapeForPipeline(m_config.outputUrl));
    }

    const QString path = m_config.outputUrl.startsWith("file://") ? QUrl(m_config.outputUrl).toLocalFile() : m_config.outputUrl;
    const QString muxer = path.endsWith(".mp4", Qt::CaseInsensitive) ? QStringLiteral("mp4mux") : QStringLiteral("matroskamux");

    return QString("%1 ! filesink location=\"%2\"").arg(muxer, escapeForPipeline(path));
}

QString GstAppSrcPublisher::buildDescription() const {

    QString description = QString("appsrc name=src is-live=true do-timestamp=true format=time max-buffers=4 leaky-type=downstream "
                                  "! queue max-size-buffers=4 leaky=downstream "
                                  "! videoconvert ! videorate "
                                  "! video/x-raw,framerate=%3/1 ")
                              .arg(m_config.fps);

    description += "! videoconvert ! " + availableEncoder(m_config.bitrateKbps, m_config.fps) + " ! h264parse config-interval=1 ! " + buildSink();

    return description;
}

bool GstAppSrcPublisher::start() {
    m_restartTimer.stop();
    teardown();
    m_stopRequested = false;

    if (availableEncoder(m_config.bitrateKbps, m_config.fps).isEmpty()) {
        emit errorOccurred("Could not find available H.264 encoder");
        return false;
    }

    const QString pipelineDesc = buildDescription();
    qDebug() << "PIPELINE STRING:" << pipelineDesc;

    GError *error = nullptr;
    m_pipeline = gst_parse_launch(pipelineDesc.toUtf8().constData(), &error);

    if (!m_pipeline) {
        emit errorOccurred(QString("Pipeline is not created: %1").arg(error ? QString::fromUtf8(error->message) : QStringLiteral("unknown error")));
        g_clear_error(&error);
        restartLater();
        return false;
    }
    g_clear_error(&error);

    m_appsrc = gst_bin_get_by_name(GST_BIN(m_pipeline), "src");
    if (!m_appsrc) {
        emit errorOccurred("appsrc element could not be found");
        teardown();
        return false;
    }

    if (gst_element_set_state(m_pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        emit errorOccurred("Unable to set the pipeline to the playing state.");
        teardown();
        restartLater();
        return false;
    }

    m_finalizeOnStop = !m_config.outputUrl.isEmpty() && !m_config.outputUrl.startsWith("rtsp://");

    m_busTimer.start();
    return true;
}

void GstAppSrcPublisher::stop() {
    m_stopRequested = true;
    m_restartTimer.stop();

    if (m_pipeline && m_appsrc && m_finalizeOnStop) {
        gst_app_src_end_of_stream(GST_APP_SRC(m_appsrc));

        GstBus *bus = gst_element_get_bus(m_pipeline);
        if (bus) {
            GstMessage *message = gst_bus_timed_pop_filtered(
                bus, 3 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
            if (message) {
                gst_message_unref(message);
            }
            gst_object_unref(bus);
        }
    }

    teardown();
}

void GstAppSrcPublisher::teardown() {
    m_busTimer.stop();

    if (m_currentCaps) {
        gst_caps_unref(m_currentCaps);
        m_currentCaps = nullptr;
    }

    if (m_appsrc) {
        gst_object_unref(m_appsrc);
        m_appsrc = nullptr;
    }

    if (m_pipeline) {
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        gst_object_unref(m_pipeline);
        m_pipeline = nullptr;
    }

    if (m_connected) {
        m_connected = false;
        emit connectionStateChanged(false);
    }
}

void GstAppSrcPublisher::restartLater() {
    if (!m_stopRequested) {
        m_restartTimer.start();
    }
}

bool GstAppSrcPublisher::applyCaps(GstCaps *caps) {
    if (!caps) {
        emit errorOccurred("Caps could not be built for the incoming frame");
        return false;
    }

    if (m_currentCaps && gst_caps_is_equal(m_currentCaps, caps)) {
        gst_caps_unref(caps);
        return true;
    }

    gst_app_src_set_caps(GST_APP_SRC(m_appsrc), caps);

    gchar *capsString = gst_caps_to_string(caps);
    qInfo() << "APPSRC CAPS:" << capsString;
    g_free(capsString);

    if (m_currentCaps) {
        gst_caps_unref(m_currentCaps);
    }
    m_currentCaps = caps;
    return true;
}

void GstAppSrcPublisher::pushBuffer(GstBuffer *buffer) {
    GST_BUFFER_DURATION(buffer) = gst_util_uint64_scale_int(GST_SECOND, 1, qMax(1, m_config.fps));

    const GstFlowReturn flowReturn = gst_app_src_push_buffer(GST_APP_SRC(m_appsrc), buffer);

    if (flowReturn != GST_FLOW_OK && flowReturn != GST_FLOW_FLUSHING) {
        emit errorOccurred(QString("appsrc rejected the frame: %1").arg(QString::fromUtf8(gst_flow_get_name(flowReturn))));
    }
}

void GstAppSrcPublisher::pushFrame(const QVideoFrame &frame) {
    if (!m_appsrc || !frame.isValid()) {
        return;
    }

    if (frame.pixelFormat() == QVideoFrame::Format_Jpeg) {
        pushJpegFrame(frame);
    } else {
        pushRawFrame(frame);
    }
}

void GstAppSrcPublisher::pushJpegFrame(const QVideoFrame &frame) {
    QVideoFrame jpegFrame = frame;
    if (!jpegFrame.map(QAbstractVideoBuffer::ReadOnly)) {
        return;
    }

    const uchar *data = jpegFrame.bits(0);
    const int size = jpegFrame.mappedBytes();

    if (data && size > 0
        && applyCaps(gst_caps_new_simple("image/jpeg",
                                         "width", G_TYPE_INT, jpegFrame.width(),
                                         "height", G_TYPE_INT, jpegFrame.height(),
                                         "framerate", GST_TYPE_FRACTION, m_config.fps, 1,
                                         nullptr))) {
        if (GstBuffer *buffer = gst_buffer_new_allocate(nullptr, size, nullptr)) {
            gst_buffer_fill(buffer, 0, data, size);
            pushBuffer(buffer);
        }
    }

    jpegFrame.unmap();
}

void GstAppSrcPublisher::pushRawFrame(const QVideoFrame &frame) {
    QVideoFrame mappedFrame = frame;
    GstVideoFormat format = toGstVideoFormat(frame.pixelFormat());
    QImage converted;

    const uchar *sourcePlanes[GST_VIDEO_MAX_PLANES] = {};
    int sourceStrides[GST_VIDEO_MAX_PLANES] = {};
    int sourcePlaneCount = 0;
    int width = 0;
    int height = 0;

    if (format != GST_VIDEO_FORMAT_UNKNOWN) {
        if (!mappedFrame.map(QAbstractVideoBuffer::ReadOnly)) {
            return;
        }

        width = mappedFrame.width();
        height = mappedFrame.height();
        sourcePlaneCount = qMin(mappedFrame.planeCount(), int(GST_VIDEO_MAX_PLANES));

        for (int plane = 0; plane < sourcePlaneCount; ++plane) {
            sourcePlanes[plane] = mappedFrame.bits(plane);
            sourceStrides[plane] = mappedFrame.bytesPerLine(plane);
        }
    } else {
        converted = toRgbImage(frame);
        if (converted.isNull()) {
            return;
        }

        format = GST_VIDEO_FORMAT_RGB;
        width = converted.width();
        height = converted.height();
        sourcePlaneCount = 1;
        sourcePlanes[0] = converted.constBits();
        sourceStrides[0] = converted.bytesPerLine();
    }

    if (width > 0 && height > 0 && sourcePlanes[0]) {
        GstVideoInfo info;
        gst_video_info_set_format(&info, format, width, height);
        GST_VIDEO_INFO_FPS_N(&info) = m_config.fps;
        GST_VIDEO_INFO_FPS_D(&info) = 1;

        if (applyCaps(gst_video_info_to_caps(&info))) {
            GstBuffer *buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
            GstVideoFrame destination;

            if (buffer && gst_video_frame_map(&destination, &info, buffer, GST_MAP_WRITE)) {
                const int planeCount = qMin(sourcePlaneCount, int(GST_VIDEO_FRAME_N_PLANES(&destination)));

                for (int plane = 0; plane < planeCount; ++plane) {
                    auto *destinationData = static_cast<guint8 *>(GST_VIDEO_FRAME_PLANE_DATA(&destination, plane));
                    const int destinationStride = GST_VIDEO_FRAME_PLANE_STRIDE(&destination, plane);
                    const int sourceStride = sourceStrides[plane];
                    const int rows = planeHeight(&info, plane);

                    if (destinationStride == sourceStride) {
                        memcpy(destinationData, sourcePlanes[plane], destinationStride * rows);
                    } else {
                        const int rowBytes = qMin(destinationStride, sourceStride);
                        for (int row = 0; row < rows; ++row) {
                            memcpy(destinationData + qsizetype(row) * destinationStride,
                                   sourcePlanes[plane] + qsizetype(row) * sourceStride,
                                   rowBytes);
                        }
                    }
                }

                gst_video_frame_unmap(&destination);
                pushBuffer(buffer);
            } else if (buffer) {
                gst_buffer_unref(buffer);
            }
        }
    }

    if (mappedFrame.isMapped()) {
        mappedFrame.unmap();
    }
}

void GstAppSrcPublisher::pollBus() {
    if (!m_pipeline) {
        return;
    }

    GstBus *bus = gst_element_get_bus(m_pipeline);
    if (!bus) {
        emit errorOccurred("Bus could not be created!");
        return;
    }

    const auto filter = static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_WARNING | GST_MESSAGE_EOS | GST_MESSAGE_STATE_CHANGED);

    while (GstMessage *message = gst_bus_pop_filtered(bus, filter)) {
        handleMessage(message);
        gst_message_unref(message);

        if (!m_pipeline) {
            break;
        }
    }

    gst_object_unref(bus);
}

void GstAppSrcPublisher::handleMessage(GstMessage *message) {
    switch (GST_MESSAGE_TYPE(message)) {

    case GST_MESSAGE_ERROR: {
        GError *error = nullptr;
        gchar *debug = nullptr;
        gst_message_parse_error(message, &error, &debug);

        emit errorOccurred(QString("%1: %2")
                               .arg(QString::fromUtf8(GST_OBJECT_NAME(GST_MESSAGE_SRC(message))), error ? QString::fromUtf8(error->message) : QStringLiteral("unknown error")));

        g_clear_error(&error);
        g_free(debug);

        teardown();
        restartLater();
        break;
    }

    case GST_MESSAGE_WARNING: {
        GError *error = nullptr;
        gchar *debug = nullptr;
        gst_message_parse_warning(message, &error, &debug);

        if (error) {
            emit errorOccurred(QString("Warning: %1").arg(QString::fromUtf8(error->message)));
        }

        g_clear_error(&error);
        g_free(debug);
        break;
    }

    case GST_MESSAGE_EOS:
        teardown();
        restartLater();
        break;

    case GST_MESSAGE_STATE_CHANGED: {
        if (GST_MESSAGE_SRC(message) != GST_OBJECT(m_pipeline)) {
            break;
        }

        GstState oldState = GST_STATE_NULL;
        GstState newState = GST_STATE_NULL;
        GstState pending = GST_STATE_NULL;
        gst_message_parse_state_changed(message, &oldState, &newState, &pending);

        const bool nowConnected = (newState == GST_STATE_PLAYING);
        if (nowConnected != m_connected) {
            m_connected = nowConnected;
            emit connectionStateChanged(m_connected);
        }
        break;
    }

    default:
        break;
    }
}
