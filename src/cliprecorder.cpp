#include "cliprecorder.h"

#include <QImage>
#include <QQuickWindow>
#include <QTimer>

ClipRecorder::ClipRecorder(QQuickWindow *window, const QString &output, int fps, int milliseconds, QObject *parent)
    : QObject(parent), window(window), output(output), size(window->size()), fps(qBound(1, fps, 60)), milliseconds(qMax(250, milliseconds)) {
}

void ClipRecorder::start() {
    QStringList arguments{
        "-y",
        "-f", "rawvideo",
        "-pix_fmt", "rgba",
        "-s", QString("%1x%2").arg(size.width()).arg(size.height()),
        "-r", QString::number(fps),
        "-i", "pipe:0",
        "-an",
        "-vf", "format=yuv420p",
        "-c:v", "libx264",
        "-preset", "veryfast",
        "-crf", "18",
        output,
    };
    encoder.setProcessChannelMode(QProcess::ForwardedChannels);
    encoder.start("ffmpeg", arguments);
    if (!encoder.waitForStarted(3000)) {
        emit finished(false, "ffmpeg did not start");
        return;
    }
    timer = new QTimer(this);
    timer->setInterval(qMax(16, qRound(1000.0 / fps)));
    connect(timer, &QTimer::timeout, this, &ClipRecorder::captureFrame);
    QTimer::singleShot(350, this, [this] { timer->start(); });
}

void ClipRecorder::captureFrame() {
    if (finishing)
        return;
    ++ticks;
    QImage image = window->grabWindow().convertToFormat(QImage::Format_RGBA8888);
    if (image.size() != size)
        image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
    if (!image.isNull()) {
        encoder.write(reinterpret_cast<const char *>(image.constBits()), image.sizeInBytes());
        ++framesWritten;
    }
    if (ticks >= qRound(fps * milliseconds / 1000.0))
        finish();
}

void ClipRecorder::finish() {
    if (finishing)
        return;
    finishing = true;
    if (timer)
        timer->stop();
    encoder.closeWriteChannel();
    const bool completed = encoder.waitForFinished(10000) && encoder.exitStatus() == QProcess::NormalExit && encoder.exitCode() == 0;
    emit finished(completed && framesWritten > 0,
                  completed ? QString("wrote %1 frames").arg(framesWritten) : QString("ffmpeg failed after %1 frames").arg(framesWritten));
}
