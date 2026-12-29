#pragma once

#include "appstate.h"
#include "icondraw.h"

#include <QFrame>
#include <QPixmap>
#include <QWidget>

class QLabel;
class QLineEdit;
class QToolButton;

class TitleBar : public QWidget {
    Q_OBJECT
public:
    explicit TitleBar(QWidget *parent = nullptr);
    void setPinned(bool pinned);
    void setDockCollapsed(bool collapsed);
signals:
    void pinClicked();
    void settingsClicked();
    void closeClicked();
    void dragStarted();
    void dragMoved();
    void dragEnded();
protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
private:
    QRectF buttonRect(int index) const;
    int buttonAt(const QPointF &pos) const;
    void updateToolTip(int hover);
    bool m_pinned = false;
    bool m_dockCollapsed = false;
    int m_hover = -1;
    bool m_dragging = false;
};

class SearchBox : public QFrame {
    Q_OBJECT
public:
    explicit SearchBox(QWidget *parent = nullptr);
    QLineEdit *edit() const { return m_edit; }
    void updateStateForText(bool hasText);
    void refreshFonts();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
private:
    void applyTheme();
    void refreshIcons();
    QLabel *m_icon = nullptr;
    QLineEdit *m_edit = nullptr;
    QToolButton *m_clearBtn = nullptr;
    bool m_focused = false;
};

class BottomBar : public QWidget {
    Q_OBJECT
public:
    explicit BottomBar(QWidget *parent = nullptr);
    QToolButton *addGroupButton() const { return m_addGroup; }
    void setStatus(const QString &text);
    void refreshFonts();
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    void applyTheme();
    QLabel *m_status = nullptr;
    QToolButton *m_addGroup = nullptr;
};
