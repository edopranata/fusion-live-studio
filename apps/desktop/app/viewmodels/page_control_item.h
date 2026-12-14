#pragma once

#include "viewmodels/input_list_model.h"

#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>

namespace fusion::ui {

// Takes mouse, wheel and keyboard over the picture of a browser input and hands them to
// its page. Lies exactly over the picture; positions are scaled to the input's frame
// size, so the size of the control window does not matter. While it has focus it keeps
// typing to itself: Space or Enter typed into a page must not trigger AUTO or CUT.
class PageControlItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(fusion::ui::InputListModel* inputModel MEMBER m_model NOTIFY targetChanged)
    Q_PROPERTY(QString inputId MEMBER m_inputId NOTIFY targetChanged)

public:
    explicit PageControlItem(QQuickItem* parent = nullptr);

signals:
    void targetChanged();

protected:
    bool event(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override { forwardMouse(event); }
    void mouseMoveEvent(QMouseEvent* event) override { forwardMouse(event); }
    void mouseReleaseEvent(QMouseEvent* event) override { forwardMouse(event); }
    void mouseDoubleClickEvent(QMouseEvent* event) override { forwardMouse(event); }
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override { forward(*event); }
    void keyReleaseEvent(QKeyEvent* event) override { forward(*event); }
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void forward(QEvent& event);
    void forwardMouse(QMouseEvent* event);
    [[nodiscard]] QPointF toPage(const QPointF& position) const;

    QPointer<InputListModel> m_model;
    QString m_inputId;
};

} // namespace fusion::ui
