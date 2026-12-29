#include "chrome.h"

#include "theme.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>

#include <windows.h>

namespace {

const int kBottomBarHeight = 42;

QColor hoverTint(const QColor &c, int alpha = 17)
{
    return QColor(c.red(), c.green(), c.blue(), alpha);
}

} // namespace

// ===========================================================================
// TitleBar
// ===========================================================================

TitleBar::TitleBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("titleBar"));
    setFixedHeight(40);
    setMouseTracking(true);
}

void TitleBar::setPinned(bool pinned)
{
    m_pinned = pinned;
    update();
}

void TitleBar::setDockCollapsed(bool collapsed)
{
    if (m_dockCollapsed == collapsed) return;
    m_dockCollapsed = collapsed;
    if (collapsed) {
        m_hover = -1;
        QToolTip::hideText();
    }
    update();
}

QRectF TitleBar::buttonRect(int index) const
{
    const qreal closeX = width() - 8.0 - 28.0;
    const qreal minX = closeX - 29.0;
    const qreal pinX = minX - 36.0;
    if (index == 0) return QRectF(pinX, 6.0, 28.0, 28.0);
    if (index == 1) return QRectF(minX, 6.0, 28.0, 28.0);
    return QRectF(closeX, 6.0, 28.0, 28.0);
}

int TitleBar::buttonAt(const QPointF &pos) const
{
    for (int i = 0; i < 3; ++i) {
        if (buttonRect(i).contains(pos)) return i;
    }
    return -1;
}

void TitleBar::updateToolTip(int hover)
{
    static const char *labels[3] = {"窗口置顶", "最小化", "关闭"};
    if (hover < 0) {
        QToolTip::hideText();
        return;
    }
    QString text = QString::fromUtf8(labels[hover]);
    if (hover == 0 && m_pinned) text = QStringLiteral("取消置顶");
    QToolTip::showText(QCursor::pos(), text, this);
}

void TitleBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    p.fillRect(rect(), c.titlebarBg);
    if (m_dockCollapsed) {
        // Only the top strip of the window stays on screen while docked to the top edge.
        // Draw a small grip there so the hover trigger area is visible.
        p.setPen(Qt::NoPen);
        p.setBrush(c.accent);
        const qreal pillW = qMin<qreal>(56.0, qMax<qreal>(28.0, width() * 0.16));
        p.drawRect(QRectF((width() - pillW) / 2.0, 1.0, pillW, 2.0));
        return;
    }
    p.setPen(QPen(c.line, 1.0));
    p.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));

    // Brand
    const QPixmap brand = makeBrandPixmap(22);
    p.drawPixmap(13, 9, brand);

    const QFont brandFont = Theme::font(13, QFont::Bold);
    const QFontMetrics bfm(brandFont);
    p.setFont(brandFont);
    p.setPen(c.text);
    const QString brandName = QStringLiteral("MyDesk");
    p.drawText(QRectF(42.0, 0, 70.0, height()), Qt::AlignLeft | Qt::AlignVCenter, brandName);

    const qreal tagX = 42.0 + bfm.horizontalAdvance(brandName) + 7.0;
    p.setPen(QPen(c.lineStrong, 1.0));
    p.drawLine(QPointF(tagX, height() / 2.0 - 7.0), QPointF(tagX, height() / 2.0 + 7.0));
    p.setFont(Theme::font(12, QFont::Normal));
    p.setPen(c.text3);
    p.drawText(QRectF(tagX + 7.0, 0, 76.0, height()), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("桌面抽屉"));

    // Divider between pin and window controls
    p.setPen(QPen(c.lineStrong, 1.0));
    const qreal dividerX = buttonRect(1).left() - 4.0;
    p.drawLine(QPointF(dividerX, height() / 2.0 - 7.0), QPointF(dividerX, height() / 2.0 + 7.0));

    // Buttons
    for (int i = 0; i < 3; ++i) {
        const QRectF r = buttonRect(i);
        const bool hover = (m_hover == i);
        if (hover) {
            p.setPen(Qt::NoPen);
            if (i == 2) p.setBrush(QColor(0xe5, 0x48, 0x4d));
            else if (i == 0 && m_pinned) p.setBrush(Theme::mix(c.accentSoft, c.accent, 0.15));
            else p.setBrush(hoverTint(c.text, 17));
            p.drawRect(r);
        } else if (i == 0 && m_pinned) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.accentSoft);
            p.drawRect(r);
        }

        QColor color = c.text2;
        if (hover) color = (i == 2) ? QColor(255, 255, 255) : c.text;
        if (i == 0 && m_pinned) color = hover ? c.accentStrong : c.accentStrong;

        const QRectF iconRect(r.center().x() - 7.5, r.center().y() - 7.5, 15.0, 15.0);
        switch (i) {
        case 0:
            drawIcon(p, IconId::Pin, iconRect, color, 1.9, m_pinned);
            break;
        case 1:
            drawIcon(p, IconId::Minus, iconRect, color, 2.0, false);
            break;
        default:
            drawIcon(p, IconId::Close, iconRect.adjusted(0.5, 0.5, -0.5, -0.5), color, 2.0, false);
            break;
        }
    }
}

void TitleBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const int idx = m_dockCollapsed ? -1 : buttonAt(QPointF(event->pos()));
    if (idx >= 0) {
        QToolTip::hideText();
        switch (idx) {
        case 0: emit pinClicked(); break;
        case 1: emit minimizeClicked(); break;
        default: emit closeClicked(); break;
        }
        return;
    }
    m_dragging = true;
    event->accept();
    emit dragStarted();
}

void TitleBar::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        emit dragMoved();
        return;
    }
    const int hover = m_dockCollapsed ? -1 : buttonAt(QPointF(event->pos()));
    if (hover != m_hover) {
        m_hover = hover;
        updateToolTip(hover);
        update();
    }
    setCursor(hover >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void TitleBar::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging) {
        m_dragging = false;
        emit dragEnded();
    }
    QWidget::mouseReleaseEvent(event);
}

void TitleBar::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    m_hover = -1;
    QToolTip::hideText();
    setCursor(Qt::ArrowCursor);
    update();
}

// ===========================================================================
// SearchBox
// ===========================================================================

SearchBox::SearchBox(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("searchBox"));
    setFixedHeight(34);
    setCursor(Qt::IBeamCursor);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 0, 8, 0);
    layout->setSpacing(7);

    m_icon = new QLabel(this);
    m_icon->setFixedSize(15, 15);
    layout->addWidget(m_icon);

    m_edit = new QLineEdit(this);
    m_edit->setObjectName(QStringLiteral("searchInput"));
    m_edit->setFrame(false);
    m_edit->setFont(Theme::font(13, QFont::Normal));
    m_edit->setPlaceholderText(QStringLiteral("搜索应用、分组或文件夹"));
    m_edit->installEventFilter(this);
    layout->addWidget(m_edit, 1);

    m_clearBtn = new QToolButton(this);
    m_clearBtn->setObjectName(QStringLiteral("searchClear"));
    m_clearBtn->setFixedSize(18, 18);
    m_clearBtn->setIconSize(QSize(11, 11));
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    m_clearBtn->setFocusPolicy(Qt::NoFocus);
    m_clearBtn->setVisible(false);
    layout->addWidget(m_clearBtn);

    m_kbd = new QLabel(QStringLiteral("Ctrl K"), this);
    m_kbd->setObjectName(QStringLiteral("searchKbd"));
    m_kbd->setFont(Theme::font(9, QFont::DemiBold));
    m_kbd->setAlignment(Qt::AlignCenter);
    m_kbd->setFixedSize(38, 16);
    layout->addWidget(m_kbd, 0, Qt::AlignVCenter);

    connect(m_clearBtn, &QToolButton::clicked, this, [this]() {
        m_edit->clear();
        m_edit->setFocus(Qt::MouseFocusReason);
    });

    applyTheme();
}

void SearchBox::refreshIcons()
{
    const Theme::Colors &c = Theme::colors();
    m_icon->setPixmap(makeIcon(IconId::Search, c.text3, 15).pixmap(15, 15));
    m_clearBtn->setIcon(makeIcon(IconId::Close, c.text2, 11, false, 2.0));
}

void SearchBox::applyTheme()
{
    refreshIcons();
    const Theme::Colors &c = Theme::colors();

    auto pal = m_edit->palette();
    pal.setColor(QPalette::PlaceholderText, c.text3);
    m_edit->setPalette(pal);

    const QString qss = QStringLiteral(R"(
QLineEdit#searchInput { background: transparent; border: none; color: %TEXT%; selection-background-color: %ACCENTSOFT%; selection-color: %TEXT%; }
QToolButton#searchClear { background-color: %CHIP%; border: none; border-radius: 0px; }
QToolButton#searchClear:hover { background-color: %CHIPHOVER%; }
QLabel#searchKbd { background-color: %KBD%; color: %TEXT3%; border: 1px solid %LINE%; border-radius: 0px; padding: 0px; }
)");
    QString s = qss;
    s.replace(QStringLiteral("%TEXT%"), Theme::css(c.text));
    s.replace(QStringLiteral("%ACCENTSOFT%"), Theme::css(c.accentSoft));
    s.replace(QStringLiteral("%CHIP%"), Theme::css(c.chipBg));
    s.replace(QStringLiteral("%CHIPHOVER%"), Theme::css(Theme::mix(c.chipBg, c.text, 0.08)));
    s.replace(QStringLiteral("%KBD%"), Theme::css(Theme::mix(c.panel, c.text, 0.03)));
    s.replace(QStringLiteral("%TEXT3%"), Theme::css(c.text3));
    s.replace(QStringLiteral("%LINE%"), Theme::css(c.line));
    setStyleSheet(s);
    update();
}

void SearchBox::updateStateForText(bool hasText)
{
    m_clearBtn->setVisible(hasText);
    m_kbd->setVisible(!hasText);
}

bool SearchBox::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        m_focused = (event->type() == QEvent::FocusIn);
        update();
    }
    return QFrame::eventFilter(watched, event);
}

void SearchBox::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(Qt::NoPen);
    p.setBrush(m_focused ? c.panel : c.inputBg);
    p.drawRect(r);
    if (m_focused) {
        p.setPen(QPen(Theme::alpha(c.accent, 138), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r);
    }
}

void SearchBox::mousePressEvent(QMouseEvent *event)
{
    m_edit->setFocus(Qt::MouseFocusReason);
    QFrame::mousePressEvent(event);
}

// ===========================================================================
// BottomBar
// ===========================================================================

BottomBar::BottomBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("bottomBar"));
    setFixedHeight(kBottomBarHeight);
    setAttribute(Qt::WA_StyledBackground, false);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 0, 10, 0);
    layout->setSpacing(6);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("statusText"));
    m_status->setFont(Theme::font(12, QFont::Normal));
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_status, 1);

    m_addGroup = new QToolButton(this);
    m_addGroup->setObjectName(QStringLiteral("addGroupBtn"));
    m_addGroup->setFixedSize(28, 28);
    m_addGroup->setIconSize(QSize(15, 15));
    m_addGroup->setIcon(makeIcon(IconId::FolderPlus, Theme::colors().text2, 15, false, 1.8));
    m_addGroup->setCursor(Qt::PointingHandCursor);
    m_addGroup->setToolTip(QStringLiteral("添加分组"));
    m_addGroup->setFocusPolicy(Qt::TabFocus);
    {
        QString qss = QStringLiteral(
            "QToolButton#addGroupBtn { background: transparent; border: none; border-radius: 0px; }"
            "QToolButton#addGroupBtn:hover { background-color: %HOVER%; }");
        qss.replace(QStringLiteral("%HOVER%"), Theme::css(hoverTint(Theme::colors().text, 17)));
        m_addGroup->setStyleSheet(qss);
    }
    layout->addWidget(m_addGroup);

    applyTheme();
}

void BottomBar::applyTheme()
{
    const Theme::Colors &c = Theme::colors();
    const QString qss = QStringLiteral(R"(
QLabel#statusText { color: %TEXT3%; background: transparent; }
)");
    QString s = qss;
    s.replace(QStringLiteral("%TEXT3%"), Theme::css(c.text3));
    setStyleSheet(s);
    update();
}

void BottomBar::setStatus(const QString &text)
{
    m_status->setText(text);
    m_status->setToolTip(text);
}

void BottomBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), c.barBg);
    p.setPen(QPen(c.line, 1.0));
    p.drawLine(QPointF(0, 0.5), QPointF(width(), 0.5));
}
