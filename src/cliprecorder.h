#pragma once

#include <QObject>
#include <QProcess>
#include <QSize>
#include <QString>

class QQuickWindow;
class QTimer;

class ClipRecorder : public QObject {
    Q_OBJECT

public:
    ClipRecorder(QQuickWindow *window, const QString &output, int fps, int milliseconds, QObject *parent = nullptr);
    void start();

signals:
    void finished(bool ok, const QString &message);

private:
    void captureFrame();
    void finish();

    QQuickWindow *window;
    QString output;
    QSize size;
    int fps;
    int milliseconds;
    QProcess encoder;
    QTimer *timer = nullptr;
    int framesWritten = 0;
    int ticks = 0;
    bool finishing = false;
};
