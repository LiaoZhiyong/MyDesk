#include "confirmoverlay.h"

#include "icondraw.h"
#include "theme.h"

#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QPixmap makeTrashBadge(const Theme::Colors &c)
{
    QPixmap pm(72, 72);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(c.dangerSoft);
    p.drawRect(QRectF(0, 0, 36, 36));
    drawIcon(p, IconId::Trash, QRectF(9, 9, 18, 18), c.danger, 2.0, false);
    return pm;
}

} // namespace

ConfirmOverlay::ConfirmOverlay(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("confirmOverlay"));
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setVisible(false);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("confirmCard"));
    m_card->setFixedWidth(352);
    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(44);
    shadow->setOffset(0, 14);
    shadow->setColor(QColor(8, 22, 17, 110));
    m_card->setGraphicsEffect(shadow);

    auto *main = new QVBoxLayout(m_card);
    main->setContentsMargins(16, 16, 16, 16);
    main->setSpacing(0);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);

    m_iconBadge = new QLabel(m_card);
    m_iconBadge->setFixedSize(36, 36);
    m_iconBadge->setAlignment(Qt::AlignCenter);
    header->addWidget(m_iconBadge, 0, Qt::AlignTop);

    auto *titleBox = new QVBoxLayout;
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(2);
    m_title = new QLabel(m_card);
    m_title->setObjectName(QStringLiteral("confirmTitle"));
    m_title->setFont(Theme::font(15, QFont::DemiBold));
    m_message = new QLabel(m_card);
    m_message->setObjectName(QStringLiteral("confirmMessage"));
    m_message->setFont(Theme::font(12, QFont::Normal));
    m_message->setWordWrap(true);
    titleBox->addWidget(m_title);
    titleBox->addWidget(m_message);
    header->addLayout(titleBox, 1);

    m_closeBtn = new QToolButton(m_card);
    m_closeBtn->setObjectName(QStringLiteral("confirmClose"));
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setIconSize(QSize(14, 14));
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setToolTip(QStringLiteral("关闭"));
    m_closeBtn->setFocusPolicy(Qt::TabFocus);
    header->addWidget(m_closeBtn, 0, Qt::AlignTop);

    main->addLayout(header);
    main->addSpacing(14);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    actions->addStretch(1);

    m_cancelBtn = new QPushButton(QStringLiteral("取消"), m_card);
    m_cancelBtn->setObjectName(QStringLiteral("confirmCancel"));
    m_cancelBtn->setFixedHeight(34);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->setFont(Theme::font(13, QFont::DemiBold));
    m_cancelBtn->setDefault(true);
    actions->addWidget(m_cancelBtn);

    m_deleteBtn = new QPushButton(QStringLiteral("删除分组"), m_card);
    m_deleteBtn->setObjectName(QStringLiteral("confirmDelete"));
    m_deleteBtn->setFixedHeight(34);
    m_deleteBtn->setCursor(Qt::PointingHandCursor);
    m_deleteBtn->setFont(Theme::font(13, QFont::DemiBold));
    actions->addWidget(m_deleteBtn);

    main->addLayout(actions);

    connect(m_closeBtn, &QToolButton::clicked, this, &ConfirmOverlay::closeOverlay);
    connect(m_cancelBtn, &QPushButton::clicked, this, &ConfirmOverlay::closeOverlay);
    connect(m_deleteBtn, &QPushButton::clicked, this, [this]() {
        if (!m_open) return;
        closeOverlay();
        emit confirmed();
    });

    for (QWidget *w : findChildren<QWidget *>()) {
        if (w && w->focusPolicy() != Qt::NoFocus)
            w->installEventFilter(this);
    }

    applyTheme();
}

void ConfirmOverlay::applyTheme()
{
    const Theme::Colors &c = Theme::colors();
    m_iconBadge->setPixmap(makeTrashBadge(c));
    m_closeBtn->setIcon(makeIcon(IconId::Close, c.text2, 14, false, 2.0));

    const QString dangerText = Theme::css(QColor(255, 255, 255));
    const QString dangerHover = Theme::css(Theme::mix(c.danger, QColor(0, 0, 0), 0.10));
    const QString qss = QStringLiteral(R"(
QFrame#confirmCard {
    background-color: %CARD%;
    border: 1px solid %LINE%;
    border-radius: 0px;
}
QLabel#confirmTitle { color: %TEXT%; background: transparent; }
QLabel#confirmMessage { color: %TEXT2%; background: transparent; }
QPushButton#confirmCancel { background-color: %GROUPBG%; color: %TEXT2%; border: none; border-radius: 0px; padding: 0 15px; }
QPushButton#confirmCancel:hover { background-color: %GROUPHOVER%; color: %TEXT%; }
QPushButton#confirmDelete { background-color: %DANGER%; color: %DANGERTEXT%; border: none; border-radius: 0px; padding: 0 17px; }
QPushButton#confirmDelete:hover { background-color: %DANGERHOVER%; }
QToolButton#confirmClose { background: transparent; border: none; border-radius: 0px; }
QToolButton#confirmClose:hover { background-color: %ROWHOVER%; }
)");
    QString s = qss;
    s.replace(QStringLiteral("%CARD%"), Theme::css(c.panel));
    s.replace(QStringLiteral("%LINE%"), Theme::css(c.line));
    s.replace(QStringLiteral("%TEXT%"), Theme::css(c.text));
    s.replace(QStringLiteral("%TEXT2%"), Theme::css(c.text2));
    s.replace(QStringLiteral("%DANGER%"), Theme::css(c.danger));
    s.replace(QStringLiteral("%DANGERTEXT%"), dangerText);
    s.replace(QStringLiteral("%DANGERHOVER%"), dangerHover);
    s.replace(QStringLiteral("%GROUPBG%"), Theme::css(c.groupBg));
    s.replace(QStringLiteral("%GROUPHOVER%"), Theme::css(c.groupBgHover));
    s.replace(QStringLiteral("%ROWHOVER%"), Theme::css(c.rowHover));
    setStyleSheet(s);
}

void ConfirmOverlay::open(const QString &title, const QString &message, const QString &confirmText)
{
    m_title->setText(title);
    m_message->setText(message);
    m_deleteBtn->setText(confirmText);
    m_open = true;
    raise();
    show();
    relayout();
    m_cancelBtn->setFocus(Qt::OtherFocusReason);
}

void ConfirmOverlay::closeOverlay()
{
    if (!m_open && !isVisible()) return;
    m_open = false;
    hide();
    if (parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
    emit closed();
}

void ConfirmOverlay::focusNextChildInOverlay(bool forward)
{
    const QList<QWidget *> order = QList<QWidget *>() << m_closeBtn << m_cancelBtn << m_deleteBtn;
    QWidget *current = QApplication::focusWidget();
    if (!current) current = focusWidget();
    int idx = -1;
    for (int i = 0; i < order.size(); ++i) {
        if (current == order[i] || (current && order[i]->isAncestorOf(current))) {
            idx = i;
            break;
        }
    }
    const int next = idx < 0
                         ? (forward ? 0 : order.size() - 1)
                         : (idx + (forward ? 1 : -1) + order.size()) % order.size();
    order[next]->setFocus(forward ? Qt::TabFocusReason : Qt::BacktabFocusReason);
}

bool ConfirmOverlay::eventFilter(QObject *watched, QEvent *event)
{
    QWidget *w = qobject_cast<QWidget *>(watched);
    if (event->type() == QEvent::KeyPress && w && (w == this || isAncestorOf(w))) {
        if (QApplication::activePopupWidget())
            return QWidget::eventFilter(watched, event);
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Tab) {
            focusNextChildInOverlay(true);
            return true;
        }
        if (ke->key() == Qt::Key_Backtab) {
            focusNextChildInOverlay(false);
            return true;
        }
        if (ke->key() == Qt::Key_Escape) {
            closeOverlay();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ConfirmOverlay::refreshFonts()
{
    m_title->setFont(Theme::font(15, QFont::DemiBold));
    m_message->setFont(Theme::font(12, QFont::Normal));
    m_cancelBtn->setFont(Theme::font(13, QFont::DemiBold));
    m_deleteBtn->setFont(Theme::font(13, QFont::DemiBold));
    relayout();
}

void ConfirmOverlay::relayout()
{
    if (!m_card) return;
    if (m_card->layout()) m_card->layout()->activate();
    m_card->adjustSize();
    const int x = (width() - m_card->width()) / 2;
    const int y = (height() - m_card->height()) / 2;
    m_card->move(qMax(0, x), qMax(0, y));
}

void ConfirmOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.fillRect(rect(), c.scrim);
}

void ConfirmOverlay::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayout();
}

void ConfirmOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton &&
        (!m_card || !m_card->geometry().contains(event->pos()))) {
        closeOverlay();
    }
    event->accept();
}

void ConfirmOverlay::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Do not treat the second click of a double click as a fresh scrim click
    // (which could close a newly opened overlay or fall through underneath).
    event->accept();
}

void ConfirmOverlay::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        closeOverlay();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}
