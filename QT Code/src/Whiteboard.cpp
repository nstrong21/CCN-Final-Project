#include "Whiteboard.h"
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <algorithm>
#include <QCryptographicHash>

Whiteboard::Whiteboard(QWidget* parent)
    : QWidget(parent), image(1000, 700, QImage::Format_RGB32) {
    image.fill(Qt::white);
    setMinimumSize(360, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::CrossCursor);
    setAccessibleName("Shared whiteboard");
}

void Whiteboard::setPenColor(const QColor& color) {
    if (color.isValid()) penColor = color;
}

void Whiteboard::setPenWidth(int width) { penWidth = std::clamp(width, 1, 30); }

void Whiteboard::clear() {
    image.fill(Qt::white);
    drawing = hasLastPoint = false;
    update();
}

// Keep a fixed logical canvas and fit it into the available space. Resizing
// changes only its display scale; it never crops or erases the stored drawing.
QRectF Whiteboard::canvasRect() const {
    const qreal scale = std::min(width() / qreal(image.width()), height() / qreal(image.height()));
    const QSizeF size(image.width() * scale, image.height() * scale);
    return QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size);
}

QPointF Whiteboard::canvasPoint(const QPointF& position) const {
    const QRectF rect = canvasRect();
    return QPointF((position.x() - rect.left()) * image.width() / rect.width(),
                   (position.y() - rect.top()) * image.height() / rect.height());
}

void Whiteboard::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(this->rect(), QColor("#dfe4ea"));
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(canvasRect(), image);
}

void Whiteboard::drawTo(const QPointF& position) {
    if (!canvasRect().contains(position)) {
        hasLastPoint = false; // Reentry begins a new segment, not a bridge.
        return;
    }
    const QPointF point = canvasPoint(position);
    if (segmentRequested)
        segmentRequested(hasLastPoint ? lastPoint : point, point, penColor, penWidth);
    lastPoint = point;
    hasLastPoint = true;
    update();
}

// Incoming updates only paint; they never send another network message.
void Whiteboard::applySegment(const QPointF& from, const QPointF& to, const QColor& color, int width) {
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (from == to) painter.drawPoint(to);
    else painter.drawLine(from, to);
    update();
}

void Whiteboard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !canvasRect().contains(event->position())) return;
    drawing = true;
    hasLastPoint = false;
    drawTo(event->position());
}

void Whiteboard::mouseMoveEvent(QMouseEvent* event) {
    if (drawing && (event->buttons() & Qt::LeftButton)) drawTo(event->position());
    else drawing = hasLastPoint = false;
}

void Whiteboard::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (drawing) drawTo(event->position());
    drawing = hasLastPoint = false;
}

void Whiteboard::resizeEvent(QResizeEvent* event) {
    drawing = hasLastPoint = false;
    QWidget::resizeEvent(event);
}

QString Whiteboard::imageHash() const {
    // Hash the fixed logical canvas, not its resized display.
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    const QByteArray pixels(reinterpret_cast<const char*>(rgba.constBits()), rgba.sizeInBytes());
    return QString::fromLatin1(QCryptographicHash::hash(pixels, QCryptographicHash::Sha256).toHex());
}
