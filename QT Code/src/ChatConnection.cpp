#include "ChatConnection.h"
#include <QtEndian>
#include <algorithm>
#include <QDateTime>
#include <QSaveFile>
#include <QStringList>
#include "TestPattern.h"

ChatConnection::ChatConnection(QObject* parent) : QObject(parent) {
    // Qt's event loop calls these handlers; no blocking waits or worker thread.
    clock.start();
    testTimer.setTimerType(Qt::PreciseTimer);
    testTimer.setInterval(testIntervalMs);
    connect(&testTimer, &QTimer::timeout, this, &ChatConnection::sendTestUpdate);
    reportTimer.setInterval(1000);
    connect(&reportTimer, &QTimer::timeout, this, &ChatConnection::reportTotals);
    reportTimer.start();
    timeout.setSingleShot(true);
    timeout.setInterval(10000);
    socket.setReadBufferSize(65536);
    connect(&timeout, &QTimer::timeout, this, [this] {
        leave();
        emit notice("Connection timed out. Check the server address and port.");
    });
    connect(&socket, &QTcpSocket::connected, this, [this] {
        if (!sendFrame('J', name)) { leave(); return; }
        if (!udp.bind(QHostAddress(QHostAddress::AnyIPv4), 0)) {
            const QString error = udp.errorString();
            leave(); emit notice("Cannot open UDP socket: " + error); return;
        }
        if (!sendFrame('U', QByteArray::number(udp.localPort()))) leave();
    });
    connect(&socket, &QTcpSocket::disconnected, this, [this] {
        if (testIsRunning()) finishTest("disconnected");
        timeout.stop();
        pending.clear();
        udp.close(); ready = false; canvas = 0;
        emit statusChanged("Disconnected", false, false);
    });
    connect(&socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        const QString reason = socket.errorString();
        leave();
        emit notice(reason);
    });
    connect(&socket, &QTcpSocket::readyRead, this, &ChatConnection::readFrames);
    connect(&udp, &QUdpSocket::readyRead, this, &ChatConnection::readUdp);
}

void ChatConnection::join(const QString& host, quint16 port, const QString& username) {
    name = username.trimmed().toUtf8();
    if (name.isEmpty() || name.size() > 24 || name.contains('\n') || name.contains('\r') || name.contains('\t')) {
        emit notice("Username must be 1–24 UTF-8 bytes, without tabs or newlines.");
        return;
    }
    if (host.trimmed().isEmpty()) { emit notice("Enter the server address."); return; }
    socket.abort();
    udp.close(); ready = false; canvas = 0;
    pending.clear();
    emit statusChanged("Connecting…", true, false);
    timeout.start();
    socket.connectToHost(host.trimmed(), port);
}

void ChatConnection::leave() {
    if (testIsRunning()) finishTest("disconnected");
    timeout.stop();
    reportTotals();
    socket.abort();
    udp.close(); ready = false; canvas = 0;
    pending.clear();
    emit statusChanged("Disconnected", false, false);
}

bool ChatConnection::sendChat(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    if (bytes.isEmpty() || bytes.size() > 2000 || bytes.contains('\n') || bytes.contains('\r')) {
        emit notice("Enter a single-line message of 1–2000 UTF-8 bytes.");
        return false;
    }
    return sendFrame('C', bytes);
}

bool ChatConnection::sendSegment(QPointF from, QPointF to, QColor color, int width) {
    // Integer coordinates refer to the same 1000 x 700 logical canvas on every client.
    const int values[] = {std::clamp(qRound(from.x()), 0, 999), std::clamp(qRound(from.y()), 0, 699),
        std::clamp(qRound(to.x()), 0, 999), std::clamp(qRound(to.y()), 0, 699),
        color.red(), color.green(), color.blue(), std::clamp(width, 1, 30)};
    QByteArray payload;
    for (int value : values) {
        if (!payload.isEmpty()) payload.append(' ');
        payload.append(QByteArray::number(value));
    }
    if (!ready) return false;
    if (sequence >= 100000) {
        ++measurements.sendErrors;
        emit notice("Trial limit reached. Export CSV, then start a new trial."); return false;
    }
    const quint64 next = sequence + 1;
    payload.prepend(QByteArray::number(canvas) + ' ' + QByteArray::number(clientId) + ' ' + QByteArray::number(next) + ' ');
    const double now = clock.nsecsElapsed() / 1e6;
    bool sent;
    if (mode == "TCP") sent = sendFrame('D', payload);
    else {
        const QByteArray packet = 'D' + payload;
        sent = udp.writeDatagram(packet, socket.peerAddress(), socket.peerPort()) == packet.size();
        if (!sent) emit notice("UDP send failed: " + udp.errorString());
    }
    if (!sent) { ++measurements.sendErrors; return false; }
    sequence = next;
    measurements.recordSend(sequence, payload.size() + (mode == "TCP" ? 5 : 1), now);
    measurements.watermark(clientId, sequence);
    return true;
}

bool ChatConnection::sendClear() { return ready && sendFrame('X', {}); }

void ChatConnection::selectMode(const QString& selected) {
    if (ready && (selected == "TCP" || selected == "UDP")) sendFrame('M', selected.toUtf8());
}

bool ChatConnection::sendFrame(char type, const QByteArray& text) {
    if (socket.state() != QAbstractSocket::ConnectedState) {
        emit notice("Connect before sending a message."); return false;
    }
    if (socket.bytesToWrite() > 65536) {
        emit notice("Outgoing messages are backed up. Wait before sending again."); return false;
    }
    QByteArray frame(4, '\0');
    qToBigEndian<quint32>(static_cast<quint32>(text.size() + 1), frame.data());
    frame.append(type);
    frame.append(text);
    if (socket.write(frame) != frame.size()) {
        emit notice("Could not queue the message."); return false;
    }
    return true;
}

void ChatConnection::readFrames() {
    pending.append(socket.readAll());
    while (pending.size() >= 4) {
        const quint32 length = qFromBigEndian<quint32>(pending.constData());
        if (length < 1 || length > 4096) {
            leave(); emit notice("Server sent an invalid frame length."); return;
        }
        if (pending.size() < 4 + static_cast<qsizetype>(length)) return;
        const char type = pending.at(4);
        const QString text = QString::fromUtf8(pending.constData() + 5, length - 1);
        pending.remove(0, 4 + length);
        if (type == 'C') emit messageReceived(text);
        else if (type == 'S') emit notice(text);
        else if (type == 'I') {
            bool ok = false;
            clientId = text.toULongLong(&ok);
            if (!ok || clientId == 0) { leave(); return; }
        } else if (type == 'W') {
            const auto fields = text.split(' ');
            if (fields.size() != 3) { leave(); return; }
            bool a, b, c;
            const quint64 trial = fields[0].toULongLong(&a);
            const quint64 sender = fields[1].toULongLong(&b);
            const quint64 total = fields[2].toULongLong(&c);
            if (!a || !b || !c || sender == 0 || total > 100000) { leave(); return; }
            if (trial == canvas) measurements.watermark(sender, total);
        } else if (type == 'M') {
            const auto fields = text.split(' ');
            bool ok = false;
            const quint64 next = fields.value(0).toULongLong(&ok);
            if (!ok || next == 0 || fields.size() != 2 ||
                (fields[1] != "TCP" && fields[1] != "UDP")) {
                leave(); emit notice("Invalid canvas state."); return;
            }
            canvas = next;
            mode = fields[1];
            resetMeasurements();
            emit clearReceived();
            emit modeChanged(mode);
        } else if (type == 'R' && text.isEmpty()) {
            timeout.stop();
            ready = true;
            emit statusChanged("Connected", true, true);
        } else if (type == 'D' || type == 'H') {
            if (!applySegment(text, type == 'H', static_cast<int>(length + 4))) { leave(); emit notice("Invalid drawing update."); return; }
        } else { leave(); emit notice("Server sent an unsupported message type."); return; }
    }
}

// One parser for both TCP and UDP. The eight drawing values have not changed.
bool ChatConnection::applySegment(const QString& text, bool history, int bytes) {
    const auto fields = text.split(' ');
    if (fields.size() != 11) return false;
    bool ok = false;
    const quint64 packetCanvas = fields[0].toULongLong(&ok);
    if (!ok) return false;
    if (packetCanvas != canvas) return true; // Ignore delayed packets from an old canvas.
    const quint64 senderId = fields[1].toULongLong(&ok);
    if (!ok || senderId == 0) return false;
    const quint64 packetSequence = fields[2].toULongLong(&ok);
    if (!ok || packetSequence < 1 || packetSequence > 100000) return false;
    int v[8];
    for (int i = 0; i < 8; ++i) {
        v[i] = fields[i + 3].toInt(&ok);
        if (!ok) return false;
    }
    if (v[0] < 0 || v[0] >= 1000 || v[1] < 0 || v[1] >= 700 ||
        v[2] < 0 || v[2] >= 1000 || v[3] < 0 || v[3] >= 700 ||
        v[4] < 0 || v[4] > 255 || v[5] < 0 || v[5] > 255 ||
        v[6] < 0 || v[6] > 255 || v[7] < 1 || v[7] > 30) return false;
    if (!history)
        measurements.recordReceive(senderId, packetSequence, clientId, bytes, clock.nsecsElapsed() / 1e6);
    emit segmentReceived(QPointF(v[0], v[1]), QPointF(v[2], v[3]), QColor(v[4], v[5], v[6]), v[7]);
    return true;
}

void ChatConnection::readUdp() {
    while (udp.hasPendingDatagrams()) {
        char buffer[512];
        QHostAddress sender;
        quint16 port = 0;
        const qint64 count = udp.readDatagram(buffer, sizeof(buffer), &sender, &port);
        if (!ready || mode != "UDP" || count < 2 || count >= 512 ||
            sender != socket.peerAddress() || port != socket.peerPort() || buffer[0] != 'D') continue;
        // No retries, sorting, or duplicate removal: show what UDP actually delivers.
        applySegment(QString::fromUtf8(buffer + 1, count - 1), false, static_cast<int>(count));
    }
}

// Report only changed totals once a second. These TCP messages carry no drawing data.
void ChatConnection::reportTotals() {
    if (!ready || sequence == lastReported) return;
    if (sendFrame('W', QByteArray::number(canvas) + ' ' + QByteArray::number(sequence)))
        lastReported = sequence;
}

void ChatConnection::resetMeasurements() {
    if (testIsRunning()) finishTest("canvas_changed");
    testIndex = 0;
    testResult = "not_run";
    testDurationMs = 0;
    emit testProgress("Ready for a fresh test.", false);
    measurements = Measurements{};
    sequence = lastReported = 0;
    measuredCanvas = canvas;
    measuredMode = mode;
    fullTrial = ready; // A late join is a partial trial until everyone starts a fresh canvas.
    startedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    clock.restart();
}

QString ChatConnection::measurementText() const {
    const auto& m = measurements;
    const QString missing = fullTrial ? QString::number(m.missing()) : "N/A (start a trial)";
    const QString rtt = m.rttSamples ? QString::number(m.rttSum / m.rttSamples, 'f', 2) + " ms" : "N/A";
    return QString("Sent: %1 | Received: %2 | Missing so far: %3 | Duplicates: %4 | Out of order: %5\n"
                   "Drawing bytes sent/received: %6 / %7 | Mean echo RTT: %8 | RTT samples: %9 | Send errors: %10")
        .arg(m.sent).arg(m.received).arg(missing).arg(m.duplicates).arg(m.outOfOrder)
        .arg(m.sentBytes).arg(m.receivedBytes).arg(rtt).arg(m.rttSamples).arg(m.sendErrors);
}

bool ChatConnection::exportCsv(const QString& path, const QString& boardHash) {
    if (testIsRunning()) { emit notice("Wait for the test to finish before exporting."); return false; }
    if (!measuredCanvas) { emit notice("Connect and start a trial first."); return false; }
    const auto& m = measurements;
    QStringList values;
    values << startedUtc << QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
           << QString::number(clientId) << QString::number(measuredCanvas) << measuredMode
           << (fullTrial ? "1" : "0") << QString::number(clock.nsecsElapsed() / 1e6, 'f', 3)
           << QString::number(m.sent) << QString::number(m.received) << QString::number(m.unique)
           << (fullTrial ? QString::number(m.expected()) : "")
           << (fullTrial ? QString::number(m.missing()) : "")
           << QString::number(m.duplicates) << QString::number(m.outOfOrder)
           << QString::number(m.sentBytes) << QString::number(m.receivedBytes)
           << QString::number(m.sendErrors) << QString::number(m.rttSamples)
           << QString::number(m.sent - m.rttSamples);
    for (double value : {m.rttMin, m.rttSamples ? m.rttSum / m.rttSamples : 0.0, m.rttMax})
        values << (m.rttSamples ? QString::number(value, 'f', 3) : "");
    values << (testResult == "not_run" ? "" : "grid_v1") << testResult
           << (testResult == "not_run" ? "" : QString::number(testUpdateCount))
           << (testResult == "not_run" ? "" : QString::number(testIntervalMs))
           << QString::number(testIndex) << QString::number(testDurationMs, 'f', 3) << (ready ? boardHash : "");
    const QByteArray data = (QString("started_utc,exported_utc,client_id,canvas,mode,full_trial,elapsed_ms,"
        "sent_updates,received_updates,unique_received,expected_updates,missing_so_far,duplicates,out_of_order,"
        "drawing_bytes_sent,drawing_bytes_received,send_errors,rtt_samples,own_echoes_pending_or_missing,"
        "rtt_min_ms,rtt_mean_ms,rtt_max_ms,test_pattern,test_status,test_planned_updates,"
        "test_interval_ms,test_attempted_updates,test_send_duration_ms,canvas_sha256\n") + values.join(',') + '\n').toUtf8();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        emit notice("CSV export failed: " + file.errorString()); return false;
    }
    emit notice("CSV exported: " + path);
    return true;
}

void ChatConnection::runTestDrawing() {
    if (!ready || testIsRunning()) return;
    if (!fullTrial || sequence != 0 || measurements.expected() != 0 || testResult != "not_run") {
        emit notice("Export your previous results, then click Start trial / clear before Run test drawing.");
        return;
    }
    testIndex = 0;
    testResult = "running";
    testClock.start();
    testTimer.start();
    emit testProgress("Sending 0 / 1000 updates", true);
}

void ChatConnection::sendTestUpdate() {
    if (!ready) { finishTest("disconnected"); return; }
    const auto line = testSegment(testIndex);
    ++testIndex;
    // Use the normal drawing path: same framing, counters and selected transport.
    if (!sendSegment(QPointF(line.x1, line.y1), QPointF(line.x2, line.y2),
                     QColor(line.red, line.green, line.blue), line.width)) {
        finishTest("send_failed"); return;
    }
    if (testIndex == testUpdateCount) { finishTest("completed"); return; }
    if (testIndex % 50 == 0)
        emit testProgress(QString("Sending %1 / %2 updates").arg(testIndex).arg(testUpdateCount), true);
}

void ChatConnection::finishTest(const QString& result) {
    testTimer.stop();
    testResult = result;
    testDurationMs = testClock.isValid() ? testClock.nsecsElapsed() / 1e6 : 0;
    if (result != "canvas_changed" && result != "disconnected") reportTotals();
    emit testProgress(QString("Test %1: %2 / %3 attempted. Wait for counters to settle, then export.")
                      .arg(result).arg(testIndex).arg(testUpdateCount), false);
    if (result != "completed") emit notice("Test stopped: " + result + ". This is not a completed test run.");
}

void ChatConnection::stopTestDrawing() {
    if (testIsRunning()) finishTest("cancelled");
}
