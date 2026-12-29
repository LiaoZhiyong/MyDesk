#pragma once

#include <QWidget>

class QFrame;
class QLabel;
class QPushButton;
class QToolButton;

class ConfirmOverlay : public QWidget {
    Q_OBJECT
public:
    explicit ConfirmOverlay(QWidget *parent = nullptr);

    void open(const QString &title, const QString &message, const QString &confirmText);
    void closeOverlay();
    bool isOpen() const { return m_open; }
    void relayout();
    void refreshFonts();

signals:
    void confirmed();
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void applyTheme();
    void focusNextChildInOverlay(bool forward);

    QFrame *m_card = nullptr;
    QLabel *m_iconBadge = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_message = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_deleteBtn = nullptr;
    QToolButton *m_closeBtn = nullptr;
    bool m_open = false;
};
