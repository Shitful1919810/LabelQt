#pragma once

#include "core/AppPreferences.h"

#include <QFont>
#include <QGraphicsItem>
#include <QString>
#include <QTextDocument>

int canvasLabelMarkerItemType();
QString canvasLabelBubbleHtml(int displayNumber, const QString& text, const QColor& color, int maxLineCharacters);

class CanvasLabelMarkerItem final : public QGraphicsItem {
public:
    CanvasLabelMarkerItem(int labelIndex, int displayNumber, bool selected, labelqt::core::LabelGroupStyle style,
                          QGraphicsItem* parent = nullptr);

    int type() const override;
    int labelIndex() const noexcept;
    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    int m_labelIndex;
    int m_displayNumber;
    bool m_selected;
    labelqt::core::LabelGroupStyle m_style;
};

class CanvasLabelTextBubbleItem final : public QGraphicsItem {
public:
    CanvasLabelTextBubbleItem(int displayNumber, QString text, labelqt::core::LabelGroupStyle style, QFont bubbleFont,
                              double opacity, int maxLineCharacters, QGraphicsItem* parent = nullptr);

    QRectF boundingRect() const override;
    void placeInViewport(const QRectF& viewport, QPointF marker);
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    void rebuildDocument();
    QRectF m_bounds;

    int m_displayNumber;
    QString m_text;
    labelqt::core::LabelGroupStyle m_style;
    QFont m_bubbleFont;
    double m_opacity{1.0};
    int m_maxLineCharacters{labelqt::core::defaultMarkerTextBubbleMaxLineCharacters};
    QTextDocument m_document;
};
