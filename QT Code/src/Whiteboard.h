#pragma once
#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QWidget>
#include <functional>

class Whiteboard : public QWidget {
public:
    explicit Whiteboard(QWidget* parent = nullptr);
    void setPenColor(const QColor& color);
    void setPenWidth(int width);
    void clear();
    QString imageHash() const;
    void applySegment(const QPointF& from, const QPointF& to, const QColor& color, int width);
    std::function<void(QPointF, QPointF, QColor, int)> segmentRequested;
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
private:
    QRectF canvasRect() const;
    QPointF canvasPoint(const QPointF& position) const;
    void drawTo(const QPointF& position);
    QImage image;
    QColor penColor = Qt::black;
    int penWidth = 3;
    bool drawing = false;
    bool hasLastPoint = false;
    QPointF lastPoint;
};
