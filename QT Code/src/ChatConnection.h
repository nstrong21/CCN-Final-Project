#pragma once
#include <QObject>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QTimer>
#include <QColor>
#include <QPointF>
#include <QElapsedTimer>
#include "Measurements.h"

// Owns the socket and protocol. The GUI only calls these public operations.
class ChatConnection : public QObject {
    Q_OBJECT
public:
    explicit ChatConnection(QObject* parent = nullptr);
    void join(const QString& host, quint16 port, const QString& username);
    void leave();
    bool sendChat(const QString& text);
    bool sendSegment(QPointF from, QPointF to, QColor color, int width);
    bool sendClear();
    void selectMode(const QString& mode);
    QString measurementText() const;
    bool exportCsv(const QString& path, const QString& boardHash);
    void runTestDrawing();
    void stopTestDrawing();
    bool testIsRunning() const { return testTimer.isActive(); }

signals:
    void statusChanged(const QString& text, bool busy, bool connected);
    void messageReceived(const QString& text);
    void notice(const QString& text);
    void segmentReceived(QPointF from, QPointF to, QColor color, int width);
    void clearReceived();
    void modeChanged(const QString& mode);
    void testProgress(const QString& text, bool running);
private:
    bool sendFrame(char type, const QByteArray& text);
    void readFrames();
    void readUdp();
    bool applySegment(const QString& text, bool history, int bytes);
    void reportTotals();
    void resetMeasurements();
    void sendTestUpdate();
    void finishTest(const QString& result);
    QTimer testTimer;
    QElapsedTimer testClock;
    QString testResult = "not_run";
    int testIndex = 0;
    double testDurationMs = 0;
    QTcpSocket socket;
    QUdpSocket udp;
    QString mode = "TCP";
    quint64 canvas = 0;
    bool ready = false;
    quint64 clientId = 0, sequence = 0, lastReported = 0;
    quint64 measuredCanvas = 0;
    QString measuredMode, startedUtc;
    bool fullTrial = false;
    QElapsedTimer clock;
    QTimer reportTimer;
    Measurements measurements;
    QTimer timeout;
    QByteArray pending;
    QByteArray name;
};
