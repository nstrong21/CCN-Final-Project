#include "ChatConnection.h"
#include "Whiteboard.h"
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QTimer>
#include <QDateTime>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWidget>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Collaborative Chat");
    QWidget window;
    window.setWindowTitle("Chat and Whiteboard — TCP / UDP drawing");
    window.resize(1180, 760);
    auto* layout = new QVBoxLayout(&window);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    auto* heading = new QLabel("Chat and Whiteboard");
    QFont titleFont = heading->font();
    titleFont.setPointSize(20);
    titleFont.setBold(true);
    heading->setFont(titleFont);
    layout->addWidget(heading);
    layout->addWidget(new QLabel("TCP chat • Shared whiteboard"));

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    layout->addWidget(splitter, 1);
    auto* chatPanel = new QWidget;
    chatPanel->setMinimumWidth(300);
    auto* chatLayout = new QVBoxLayout(chatPanel);
    chatLayout->setContentsMargins(0, 0, 0, 0);
    splitter->addWidget(chatPanel);

    auto* group = new QGroupBox("Connection");
    auto* form = new QFormLayout(group);
    auto* host = new QLineEdit("127.0.0.1");
    auto* port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(5000);
    auto* username = new QLineEdit("Nathan");
    auto* toggle = new QPushButton("Connect");
    auto* status = new QLabel("Disconnected");
    status->setAccessibleName("Connection status");
    auto* connectionRow = new QHBoxLayout;
    connectionRow->addWidget(toggle);
    connectionRow->addWidget(status, 1);
    form->addRow("Server address", host);
    form->addRow("Port", port);
    form->addRow("Username", username);
    form->addRow(connectionRow);
    chatLayout->addWidget(group);

    auto* history = new QPlainTextEdit;
    history->setReadOnly(true);
    history->setMaximumBlockCount(2000);
    history->setPlaceholderText("Messages and connection notices appear here.");
    history->setAccessibleName("Chat history");
    chatLayout->addWidget(history, 1);
    auto* messageRow = new QHBoxLayout;
    auto* message = new QLineEdit;
    message->setPlaceholderText("Type a message and press Enter");
    message->setAccessibleName("Message");
    auto* send = new QPushButton("Send");
    message->setEnabled(false);
    send->setEnabled(false);
    messageRow->addWidget(message, 1);
    messageRow->addWidget(send);
    chatLayout->addLayout(messageRow);

    auto* boardPanel = new QWidget;
    auto* boardLayout = new QVBoxLayout(boardPanel);
    boardLayout->setContentsMargins(8, 0, 0, 0);
    auto* boardTitle = new QLabel("Whiteboard — TCP");
    QFont boardFont = boardTitle->font();
    boardFont.setBold(true);
    boardTitle->setFont(boardFont);
    boardLayout->addWidget(boardTitle);
    auto* controls = new QHBoxLayout;
    auto* color = new QPushButton("Pen color");
    auto* swatch = new QLabel;
    swatch->setFixedSize(24, 24);
    swatch->setStyleSheet("background: #000000; border: 1px solid #777;");
    swatch->setToolTip("Current pen color: #000000");
    auto* thickness = new QSpinBox;
    thickness->setRange(1, 30);
    thickness->setValue(3);
    thickness->setSuffix(" px");
    thickness->setAccessibleName("Pen thickness in canvas pixels");
    auto* clear = new QPushButton("Clear canvas");
    auto* transport = new QComboBox;
    transport->addItems({"TCP", "UDP"});
    transport->setEnabled(false);
    transport->setToolTip("Changes the drawing mode for everyone and clears the canvas.");
    controls->addWidget(new QLabel("Drawing mode"));
    controls->addWidget(transport);
    controls->addWidget(color);
    controls->addWidget(swatch);
    controls->addWidget(new QLabel("Width"));
    controls->addWidget(thickness);
    controls->addStretch();
    controls->addWidget(clear);
    boardLayout->addLayout(controls);
    auto* board = new Whiteboard;
    boardLayout->addWidget(board, 1);
    auto* hint = new QLabel("Start trial, Clear, or changing mode resets counters for everyone. Export before resetting. Stop drawing and wait at least 2 seconds before export.");
    hint->setWordWrap(true);
    boardLayout->addWidget(hint);
    auto* trialControls = new QHBoxLayout;
    auto* startTrial = new QPushButton("Start trial / clear");
    startTrial->setEnabled(false);
    auto* exportCsv = new QPushButton("Export CSV");
    trialControls->addWidget(startTrial);
    trialControls->addWidget(exportCsv);
    boardLayout->addLayout(trialControls);
    auto* testControls = new QHBoxLayout;
    auto* runTest = new QPushButton("Run test drawing");
    auto* stopTest = new QPushButton("Stop test");
    runTest->setEnabled(false);
    stopTest->setEnabled(false);
    testControls->addWidget(runTest);
    testControls->addWidget(stopTest);
    boardLayout->addLayout(testControls);
    auto* testStatus = new QLabel("Test: 1,000 updates at a target of 50 per second. Run from ONE client.");
    testStatus->setWordWrap(true);
    boardLayout->addWidget(testStatus);
    auto* statsLabel = new QLabel;
    statsLabel->setWordWrap(true);
    boardLayout->addWidget(statsLabel);
    splitter->addWidget(boardPanel);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({370, 750});
    QColor currentColor = Qt::black;
    QObject::connect(color, &QPushButton::clicked, &window, [&] {
        const QColor selected = QColorDialog::getColor(currentColor, &window, "Choose pen color");
        if (!selected.isValid()) return;
        currentColor = selected;
        board->setPenColor(selected);
        swatch->setStyleSheet(QString("background: %1; border: 1px solid #777;").arg(selected.name()));
        swatch->setToolTip("Current pen color: " + selected.name());
    });
    QObject::connect(thickness, &QSpinBox::valueChanged, board, &Whiteboard::setPenWidth);


    ChatConnection network;
    bool clientConnected = false;
    board->setEnabled(false);
    clear->setEnabled(false);
    board->segmentRequested = [&](QPointF from, QPointF to, QColor color, int width) {
        if (!network.testIsRunning()) network.sendSegment(from, to, color, width);
    };
    QObject::connect(clear, &QPushButton::clicked, &network, [&] { network.sendClear(); });
    QObject::connect(&network, &ChatConnection::segmentReceived, board, &Whiteboard::applySegment);
    QObject::connect(&network, &ChatConnection::clearReceived, board, &Whiteboard::clear);
    QObject::connect(transport, &QComboBox::activated, &window, [&](int index) {
        network.selectMode(transport->itemText(index));
    });
    QObject::connect(&network, &ChatConnection::modeChanged, &window, [&](const QString& mode) {
        transport->setCurrentText(mode); // activated only fires for user actions.
        boardTitle->setText("Whiteboard — " + mode);
    });
    QObject::connect(startTrial, &QPushButton::clicked, &network, [&] { network.sendClear(); });
    QObject::connect(runTest, &QPushButton::clicked, &network, &ChatConnection::runTestDrawing);
    QObject::connect(stopTest, &QPushButton::clicked, &network, &ChatConnection::stopTestDrawing);
    QObject::connect(&network, &ChatConnection::testProgress, &window, [&](const QString& text, bool running) {
        testStatus->setText(text);
        runTest->setEnabled(clientConnected && !running);
        stopTest->setEnabled(running);
        board->setEnabled(clientConnected && !running);
        clear->setEnabled(clientConnected && !running);
        startTrial->setEnabled(clientConnected && !running);
        transport->setEnabled(clientConnected && !running);
        exportCsv->setEnabled(!running);
    });
    QObject::connect(exportCsv, &QPushButton::clicked, &window, [&] {
        const QString path = QFileDialog::getSaveFileName(&window, "Export trial summary",
            "whiteboard_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv", "CSV files (*.csv)");
        if (!path.isEmpty()) network.exportCsv(path, board->imageHash());
    });
    QTimer statsTimer;
    QObject::connect(&statsTimer, &QTimer::timeout, &window, [&] { statsLabel->setText(network.measurementText()); });
    statsTimer.start(250);
    bool busy = false;
    QObject::connect(toggle, &QPushButton::clicked, &window, [&] {
        if (busy) network.leave();
        else network.join(host->text(), static_cast<quint16>(port->value()), username->text());
    });
    QObject::connect(&network, &ChatConnection::statusChanged, &window,
        [&](const QString& text, bool active, bool connected) {
            busy = active;
            clientConnected = connected;
            runTest->setEnabled(connected && !network.testIsRunning());
            status->setText(text);
            toggle->setText(connected ? "Disconnect" : active ? "Cancel" : "Connect");
            host->setEnabled(!active);
            port->setEnabled(!active);
            username->setEnabled(!active);
            message->setEnabled(connected);
            send->setEnabled(connected);
            board->setEnabled(connected);
            clear->setEnabled(connected);
            transport->setEnabled(connected);
            startTrial->setEnabled(connected);
            if (!connected) board->clear();
            if (connected) message->setFocus();
        });
    auto append = [=](const QString& text) {
        // Plain text prevents a chat message being interpreted as HTML.
        history->appendPlainText(QDateTime::currentDateTime().toString("[HH:mm:ss] ") + text);
    };
    QObject::connect(&network, &ChatConnection::messageReceived, &window, append);
    QObject::connect(&network, &ChatConnection::notice, &window,
        [=](const QString& text) { append("[system] " + text); });
    auto sendMessage = [&] {
        if (network.sendChat(message->text())) message->clear();
        message->setFocus();
    };
    QObject::connect(send, &QPushButton::clicked, &window, sendMessage);
    QObject::connect(message, &QLineEdit::returnPressed, &window, sendMessage);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &network, &ChatConnection::leave);
    window.show();
    return app.exec();
}
