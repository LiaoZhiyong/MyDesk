#include "settingsoverlay.h"

#include "icondraw.h"
#include "theme.h"
#include "version.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFontDatabase>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QPixmap makeSettingsBadge(const Theme::Colors &c)
{
    QPixmap pm(72, 72);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(c.accentSoft);
    p.drawRect(QRectF(0, 0, 36, 36));
    drawIcon(p, IconId::Settings, QRectF(9, 9, 18, 18), c.accentStrong, 1.9, false);
    return pm;
}

void drawChevron(QPainter &p, const QPointF &center, qreal halfSize, bool up, const QColor &color)
{
    QPen pen(color, 1.5);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const qreal dir = up ? 1.0 : -1.0;
    QPolygonF poly;
    poly << QPointF(center.x() - halfSize, center.y() + halfSize * 0.6 * dir)
         << QPointF(center.x(), center.y() - halfSize * 0.6 * dir)
         << QPointF(center.x() + halfSize, center.y() + halfSize * 0.6 * dir);
    p.drawPolyline(poly);
}

// Flat, square-styled font combo box painted manually so no native Windows chrome leaks in.
class FlatComboBox : public QComboBox {
public:
    explicit FlatComboBox(QWidget *parent = nullptr)
        : QComboBox(parent)
    {
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);

        view()->setFrameShape(QFrame::NoFrame);
        view()->setMouseTracking(true);
        if (auto *listView = dynamic_cast<QListView *>(view())) {
            listView->setSpacing(0);
            listView->setUniformItemSizes(true);
        }
        view()->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view()->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view()->setItemDelegate(new FlatItemDelegate(view()));
        stylePopup();
    }

    void stylePopup()
    {
        const Theme::Colors &c = Theme::colors();
        view()->setStyleSheet(QStringLiteral(R"(
QAbstractItemView {
    background-color: %PANEL%;
    border: 1px solid %LINESTRONG%;
    border-radius: 0px;
    outline: none;
}
QScrollBar:vertical {
    background: %PANEL%;
    width: 8px;
    margin: 2px 2px 2px 0;
    border: none;
}
QScrollBar::handle:vertical {
    background: %CHIP%;
    min-height: 28px;
    border-radius: 3px;
}
QScrollBar::handle:vertical:hover { background: %TEXTHINT%; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; border: none; background: none; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }
)")
            .replace(QStringLiteral("%PANEL%"), Theme::css(c.panel))
            .replace(QStringLiteral("%LINESTRONG%"), Theme::css(c.lineStrong))
            .replace(QStringLiteral("%CHIP%"), Theme::css(Theme::mix(c.chipBg, c.text, 0.12)))
            .replace(QStringLiteral("%TEXTHINT%"), Theme::css(c.text3)));
        if (QWidget *container = view()->parentWidget()) {
            container->setStyleSheet(QStringLiteral("QComboBoxPrivateContainer { border: none; background-color: %1; }")
                                         .arg(Theme::css(c.panel)));
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Colors &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool active = hasFocus() || m_popupOpen;
        p.setPen(Qt::NoPen);
        p.setBrush(active || m_hover ? c.panel : c.windowBg);
        p.drawRect(QRectF(0, 0, width(), height()));

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(active ? Theme::alpha(c.accent, 150) : (m_hover ? Theme::mix(c.lineStrong, c.text, 0.12) : c.lineStrong), 1.0));
        p.drawRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0));

        const QRect textRect(10, 0, qMax(0, width() - 10 - 30), height());
        p.setFont(font());
        p.setPen(c.text);
        p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(font()).elidedText(currentText(), Qt::ElideRight, textRect.width()));

        // Thin divider before the arrow zone and custom vector chevron.
        p.setPen(QPen(c.line, 1.0));
        p.drawLine(QPointF(width() - 28.5, 7.0), QPointF(width() - 28.5, height() - 7.0));
        drawChevron(p, QPointF(width() - 14.0, height() / 2.0 + (m_popupOpen ? 1.0 : 0.0)),
                    4.0, m_popupOpen, active ? c.accentStrong : c.text2);
    }

    void showPopup() override
    {
        QComboBox::showPopup();
        m_popupOpen = true;
        if (QWidget *w = view()->window()) w->raise();
        update();
    }

    void hidePopup() override
    {
        QComboBox::hidePopup();
        m_popupOpen = false;
        update();
    }

    void enterEvent(QEvent *event) override
    {
        m_hover = true;
        update();
        QComboBox::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QComboBox::leaveEvent(event);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        QComboBox::focusInEvent(event);
        update();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        QComboBox::focusOutEvent(event);
        update();
    }

private:
    class FlatItemDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
        {
            return QSize(160, 32);
        }
        void paint(QPainter *painter, const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
        {
            const Theme::Colors &c = Theme::colors();
            const bool selected = option.state & QStyle::State_Selected;
            const bool hovered = option.state & QStyle::State_MouseOver;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            painter->setPen(Qt::NoPen);
            if (selected) {
                painter->setBrush(c.selectBg);
                painter->drawRect(option.rect);
                painter->setBrush(c.selectBar);
                painter->drawRect(QRectF(option.rect.left(), option.rect.top(), 2.5, option.rect.height()));
            } else if (hovered) {
                painter->setBrush(c.rowHover);
                painter->drawRect(option.rect);
            }
            painter->setFont(Theme::font(13, QFont::Normal));
            painter->setPen(selected ? c.accentStrong : c.text);
            const QRectF textRect = QRectF(option.rect).adjusted(12.0, 0.0, -10.0, 0.0);
            const QString text = QFontMetrics(Theme::font(13, QFont::Normal))
                                     .elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight,
                                                 static_cast<int>(textRect.width()));
            painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);
            painter->restore();
        }
    };

    bool m_hover = false;
    bool m_popupOpen = false;
};

// Flat numeric spin box with custom right-hand +/- chevron buttons and styled QLineEdit area.
class FlatSpinBox : public QSpinBox {
public:
    explicit FlatSpinBox(QWidget *parent = nullptr)
        : QSpinBox(parent)
    {
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        lineEdit()->setFrame(false);
        lineEdit()->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        refreshLineEdit();
    }

    void refreshLineEdit()
    {
        const Theme::Colors &c = Theme::colors();
        lineEdit()->setFont(font());
        lineEdit()->setStyleSheet(QStringLiteral(
            "QLineEdit { background: transparent; border: none; padding: 0px 8px; color: %1; "
            "selection-background-color: %2; selection-color: %3; }")
            .arg(Theme::css(c.text), Theme::css(c.accentSoft), Theme::css(c.text)));
        updateGeometry();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme::Colors &c = Theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool focused = hasFocus() || lineEdit()->hasFocus();
        p.setPen(Qt::NoPen);
        p.setBrush(focused ? c.panel : c.windowBg);
        p.drawRect(QRectF(0, 0, width(), height()));

        // Button hover tint
        const int btnX = width() - kBtnWidth;
        if (m_hoverBtn != 0) {
            p.setBrush(c.rowHover);
            const QRectF hr(btnX, 1.0, kBtnWidth - 1.0, (height() - 2.0) / 2.0);
            p.drawRect(m_hoverBtn == 1 ? hr : hr.translated(0.0, hr.height()));
        }

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(focused ? Theme::alpha(c.accent, 150) : (m_hover ? Theme::mix(c.lineStrong, c.text, 0.12) : c.lineStrong), 1.0));
        p.drawRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0));

        p.setPen(QPen(c.line, 1.0));
        p.drawLine(QPointF(btnX + 0.5, 5.0), QPointF(btnX + 0.5, height() - 5.0));
        p.drawLine(QPointF(btnX + 5.0, height() / 2.0), QPointF(width() - 5.0, height() / 2.0));

        const qreal cx = btnX + kBtnWidth / 2.0;
        drawChevron(p, QPointF(cx, height() * 0.25 + 0.5), 3.2, true, m_hoverBtn == 1 ? c.accentStrong : c.text2);
        drawChevron(p, QPointF(cx, height() * 0.75 - 0.5), 3.2, false, m_hoverBtn == 2 ? c.accentStrong : c.text2);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QSpinBox::resizeEvent(event);
        lineEdit()->setGeometry(1, 1, qMax(0, width() - kBtnWidth - 1), height() - 2);
    }

    void changeEvent(QEvent *event) override
    {
        QSpinBox::changeEvent(event);
        if (event->type() == QEvent::FontChange) refreshLineEdit();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && event->pos().x() >= width() - kBtnWidth) {
            setFocus(Qt::MouseFocusReason);
            if (event->pos().y() < height() / 2.0) stepUp();
            else stepDown();
            event->accept();
            return;
        }
        QSpinBox::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        int btn = 0;
        if (event->pos().x() >= width() - kBtnWidth)
            btn = event->pos().y() < height() / 2.0 ? 1 : 2;
        if (btn != m_hoverBtn) {
            m_hoverBtn = btn;
            update();
        }
        setCursor(btn != 0 ? Qt::PointingHandCursor : Qt::IBeamCursor);
        QSpinBox::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        m_hoverBtn = 0;
        setCursor(Qt::ArrowCursor);
        update();
        QSpinBox::leaveEvent(event);
    }

    void enterEvent(QEvent *event) override
    {
        m_hover = true;
        update();
        QSpinBox::enterEvent(event);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        QSpinBox::focusInEvent(event);
        update();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        QSpinBox::focusOutEvent(event);
        update();
    }

private:
    static constexpr int kBtnWidth = 28;
    bool m_hover = false;
    int m_hoverBtn = 0;
};

} // namespace

SettingsOverlay::SettingsOverlay(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("settingsOverlay"));
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setVisible(false);
    setFocusPolicy(Qt::StrongFocus);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("settingsCard"));
    m_card->setFixedWidth(352);
    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(44);
    shadow->setOffset(0, 14);
    shadow->setColor(QColor(8, 22, 17, 110));
    m_card->setGraphicsEffect(shadow);

    auto *main = new QVBoxLayout(m_card);
    main->setContentsMargins(16, 16, 16, 16);
    main->setSpacing(0);

    // Header
    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);

    m_iconBadge = new QLabel(m_card);
    m_iconBadge->setFixedSize(36, 36);
    m_iconBadge->setAlignment(Qt::AlignCenter);
    header->addWidget(m_iconBadge, 0, Qt::AlignTop);

    auto *titleBox = new QVBoxLayout;
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(0);
    m_title = new QLabel(QStringLiteral("设置"), m_card);
    m_title->setObjectName(QStringLiteral("settingsTitle"));
    titleBox->addWidget(m_title);
    m_versionLabel = new QLabel(QStringLiteral("版本 v%1").arg(QStringLiteral(MYDESK_VERSION)), m_card);
    m_versionLabel->setObjectName(QStringLiteral("settingsVersion"));
    titleBox->addWidget(m_versionLabel);
    header->addLayout(titleBox, 1);

    m_closeBtn = new QToolButton(m_card);
    m_closeBtn->setObjectName(QStringLiteral("settingsClose"));
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setIconSize(QSize(14, 14));
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setToolTip(QStringLiteral("关闭"));
    m_closeBtn->setFocusPolicy(Qt::TabFocus);
    header->addWidget(m_closeBtn, 0, Qt::AlignTop);

    main->addLayout(header);
    main->addSpacing(14);

    // Font family and size share one compact row.
    auto *fontRow = new QHBoxLayout;
    fontRow->setContentsMargins(0, 0, 0, 0);
    fontRow->setSpacing(8);

    m_fontLabel = new QLabel(QStringLiteral("字体"), m_card);
    m_fontLabel->setObjectName(QStringLiteral("settingsLabel"));
    fontRow->addWidget(m_fontLabel);

    m_fontCombo = new FlatComboBox(m_card);
    m_fontCombo->setObjectName(QStringLiteral("settingsFontCombo"));
    m_fontCombo->setFixedHeight(34);
    // Enumerating system fonts is deferred to the first open() so startup stays fast.
    m_fontCombo->addItem(QStringLiteral("默认字体"), QString());
    fontRow->addWidget(m_fontCombo, 1);

    m_sizeLabel = new QLabel(QStringLiteral("字号"), m_card);
    m_sizeLabel->setObjectName(QStringLiteral("settingsLabel"));
    fontRow->addWidget(m_sizeLabel);

    m_fontSizeSpin = new FlatSpinBox(m_card);
    m_fontSizeSpin->setObjectName(QStringLiteral("settingsFontSizeSpin"));
    m_fontSizeSpin->setRange(10, 20);
    m_fontSizeSpin->setSingleStep(1);
    m_fontSizeSpin->setSuffix(QStringLiteral(" px"));
    m_fontSizeSpin->setFixedSize(84, 34);
    m_fontSizeSpin->setToolTip(QStringLiteral("12 px 为默认基准字号"));
    m_fontSizeSpin->setKeyboardTracking(false);
    fontRow->addWidget(m_fontSizeSpin);
    main->addLayout(fontRow);
    main->addSpacing(14);

    m_previewLabel = new QLabel(m_card);
    m_previewLabel->setObjectName(QStringLiteral("settingsPreview"));
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setFixedHeight(38);
    m_previewLabel->setText(QStringLiteral("预览：桌面抽屉 MyDesk 123"));
    main->addWidget(m_previewLabel);
    main->addSpacing(14);

    auto *launchModeRow = new QHBoxLayout;
    launchModeRow->setContentsMargins(0, 0, 0, 0);
    launchModeRow->setSpacing(12);
    m_launchModeLabel = new QLabel(QStringLiteral("启动方式"), m_card);
    m_launchModeLabel->setObjectName(QStringLiteral("settingsLabel"));
    launchModeRow->addWidget(m_launchModeLabel);

    m_launchModeCombo = new FlatComboBox(m_card);
    m_launchModeCombo->setObjectName(QStringLiteral("settingsLaunchModeCombo"));
    m_launchModeCombo->setFixedHeight(34);
    m_launchModeCombo->addItem(QStringLiteral("双击运行"), false);
    m_launchModeCombo->addItem(QStringLiteral("单击运行"), true);
    m_launchModeCombo->setToolTip(QStringLiteral("选择单击或双击应用、文件夹条目来启动或打开"));
    launchModeRow->addWidget(m_launchModeCombo, 1);
    main->addLayout(launchModeRow);
    main->addSpacing(12);

    m_launchAtLoginCheck = new QCheckBox(QStringLiteral("开机启动"), m_card);
    m_launchAtLoginCheck->setObjectName(QStringLiteral("settingsLaunchAtLogin"));
    m_launchAtLoginCheck->setCursor(Qt::PointingHandCursor);
    m_launchAtLoginCheck->setToolTip(QStringLiteral("登录 Windows 后自动运行 MyDesk"));
    main->addWidget(m_launchAtLoginCheck);
    main->addSpacing(10);

    m_updateStatusLabel = new QLabel(QStringLiteral("可自动检查新版本并在线升级"), m_card);
    m_updateStatusLabel->setObjectName(QStringLiteral("settingsUpdateStatus"));
    m_updateStatusLabel->setFixedHeight(20);
    main->addWidget(m_updateStatusLabel);
    main->addSpacing(6);

    auto *updateRow = new QHBoxLayout;
    updateRow->setContentsMargins(0, 0, 0, 0);
    updateRow->setSpacing(8);
    m_autoCheckUpdateCheck = new QCheckBox(QStringLiteral("自动检查更新"), m_card);
    m_autoCheckUpdateCheck->setObjectName(QStringLiteral("settingsAutoCheckUpdate"));
    m_autoCheckUpdateCheck->setCursor(Qt::PointingHandCursor);
    m_autoCheckUpdateCheck->setToolTip(QStringLiteral("启动后自动检查 GitHub 新版本"));
    updateRow->addWidget(m_autoCheckUpdateCheck);
    updateRow->addStretch(1);

    m_checkUpdateBtn = new QPushButton(QStringLiteral("检查更新"), m_card);
    m_checkUpdateBtn->setObjectName(QStringLiteral("settingsCheckUpdate"));
    m_checkUpdateBtn->setFixedHeight(30);
    m_checkUpdateBtn->setCursor(Qt::PointingHandCursor);
    m_checkUpdateBtn->setFocusPolicy(Qt::TabFocus);
    updateRow->addWidget(m_checkUpdateBtn);

    m_upgradeBtn = new QPushButton(QStringLiteral("立即升级"), m_card);
    m_upgradeBtn->setObjectName(QStringLiteral("settingsUpgrade"));
    m_upgradeBtn->setFixedHeight(30);
    m_upgradeBtn->setCursor(Qt::PointingHandCursor);
    m_upgradeBtn->setFocusPolicy(Qt::TabFocus);
    m_upgradeBtn->setVisible(false);
    updateRow->addWidget(m_upgradeBtn);
    main->addLayout(updateRow);
    main->addSpacing(12);

    // Actions
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    m_resetBtn = new QPushButton(QStringLiteral("恢复默认"), m_card);
    m_resetBtn->setObjectName(QStringLiteral("settingsReset"));
    m_resetBtn->setFixedHeight(34);
    m_resetBtn->setCursor(Qt::PointingHandCursor);
    m_resetBtn->setFocusPolicy(Qt::TabFocus);
    actions->addWidget(m_resetBtn);
    actions->addStretch(1);

    m_doneBtn = new QPushButton(QStringLiteral("完成"), m_card);
    m_doneBtn->setObjectName(QStringLiteral("settingsDone"));
    m_doneBtn->setFixedHeight(34);
    m_doneBtn->setCursor(Qt::PointingHandCursor);
    m_doneBtn->setDefault(true);
    m_doneBtn->setFocusPolicy(Qt::TabFocus);
    actions->addWidget(m_doneBtn);
    main->addLayout(actions);

    connect(m_closeBtn, &QToolButton::clicked, this, &SettingsOverlay::closeOverlay);
    connect(m_doneBtn, &QPushButton::clicked, this, &SettingsOverlay::closeOverlay);
    connect(m_resetBtn, &QPushButton::clicked, this, &SettingsOverlay::resetToDefaults);
    connect(m_fontCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { emitCurrentSettings(); });
    connect(m_fontSizeSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { emitCurrentSettings(); });
    connect(m_launchAtLoginCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_loading) emit launchAtLoginRequested(checked);
    });
    connect(m_launchModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (!m_loading) emit launchModeRequested(m_launchModeCombo->currentData().toBool());
            });
    connect(m_autoCheckUpdateCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_loading) emit autoUpdateCheckRequested(checked);
    });
    connect(m_checkUpdateBtn, &QPushButton::clicked, this, &SettingsOverlay::checkUpdateRequested);
    connect(m_upgradeBtn, &QPushButton::clicked, this, &SettingsOverlay::upgradeRequested);

    for (QWidget *w : findChildren<QWidget *>()) {
        if (w && w->focusPolicy() != Qt::NoFocus)
            w->installEventFilter(this);
    }

    applyTheme();
    refreshFontsInternal();
}

void SettingsOverlay::applyTheme()
{
    const Theme::Colors &c = Theme::colors();
    m_iconBadge->setPixmap(makeSettingsBadge(c));
    m_closeBtn->setIcon(makeIcon(IconId::Close, c.text2, 14, false, 2.0));

    const QString qss = QStringLiteral(R"(
QFrame#settingsCard { background-color: %CARD%; border: 1px solid %LINE%; border-radius: 0px; }
QLabel#settingsTitle { color: %TEXT%; background: transparent; }
QLabel#settingsVersion, QLabel#settingsUpdateStatus { color: %TEXT3%; background: transparent; }
QLabel#settingsLabel { color: %TEXT2%; background: transparent; }
QLabel#settingsHint { color: %TEXT3%; background: transparent; }
QCheckBox#settingsLaunchAtLogin, QCheckBox#settingsAutoCheckUpdate { color: %TEXT%; background: transparent; spacing: 6px; }
QLabel#settingsPreview {
    background-color: %INPUTBG%;
    border: 1px solid %LINE%;
    border-radius: 0px;
    color: %TEXT%;
}
QPushButton#settingsReset { background-color: %GROUPBG%; color: %TEXT2%; border: none; border-radius: 0px; padding: 0 13px; }
QPushButton#settingsReset:hover { background-color: %GROUPHOVER%; color: %TEXT%; }
QPushButton#settingsDone, QPushButton#settingsUpgrade { background-color: %PRIMARY%; color: %PRIMARYTEXT%; border: none; border-radius: 0px; padding: 0 14px; }
QPushButton#settingsDone:hover, QPushButton#settingsUpgrade:hover { background-color: %PRIMARYHOVER%; }
QPushButton#settingsCheckUpdate { background-color: %GROUPBG%; color: %TEXT2%; border: none; border-radius: 0px; padding: 0 12px; }
QPushButton#settingsCheckUpdate:hover { background-color: %GROUPHOVER%; color: %TEXT%; }
QPushButton#settingsCheckUpdate:disabled, QPushButton#settingsUpgrade:disabled { color: %TEXT3%; }
QToolButton#settingsClose { background: transparent; border: none; border-radius: 0px; }
QToolButton#settingsClose:hover { background-color: %ROWHOVER%; }
)");
    const QString accentBorder = Theme::css(Theme::alpha(c.accent, 140));
    QString s = qss;
    s.replace(QStringLiteral("%CARD%"), Theme::css(c.panel));
    s.replace(QStringLiteral("%LINE%"), Theme::css(c.line));
    s.replace(QStringLiteral("%LINESTRONG%"), Theme::css(c.lineStrong));
    s.replace(QStringLiteral("%TEXT%"), Theme::css(c.text));
    s.replace(QStringLiteral("%TEXT2%"), Theme::css(c.text2));
    s.replace(QStringLiteral("%TEXT3%"), Theme::css(c.text3));
    s.replace(QStringLiteral("%INPUTBG%"), Theme::css(c.inputBg));
    s.replace(QStringLiteral("%WINBG%"), Theme::css(c.windowBg));
    s.replace(QStringLiteral("%PANEL%"), Theme::css(c.panel));
    s.replace(QStringLiteral("%ACCENT%"), Theme::css(c.accent));
    s.replace(QStringLiteral("%ACCENTBORDER%"), accentBorder);
    s.replace(QStringLiteral("%ACCENTSTRONG%"), Theme::css(c.accentStrong));
    s.replace(QStringLiteral("%SELECTBG%"), Theme::css(c.selectBg));
    s.replace(QStringLiteral("%GROUPBG%"), Theme::css(c.groupBg));
    s.replace(QStringLiteral("%GROUPHOVER%"), Theme::css(c.groupBgHover));
    s.replace(QStringLiteral("%PRIMARY%"), Theme::css(c.primaryBg));
    s.replace(QStringLiteral("%PRIMARYHOVER%"), Theme::css(c.primaryHover));
    s.replace(QStringLiteral("%PRIMARYTEXT%"), Theme::css(c.primaryText));
    s.replace(QStringLiteral("%ROWHOVER%"), Theme::css(c.rowHover));
    setStyleSheet(s);
}

void SettingsOverlay::refreshFontsInternal()
{
    m_title->setFont(Theme::font(15, QFont::DemiBold));
    m_versionLabel->setFont(Theme::font(11, QFont::Normal));
    m_updateStatusLabel->setFont(Theme::font(12, QFont::Normal));
    m_autoCheckUpdateCheck->setFont(Theme::font(12, QFont::Normal));
    m_checkUpdateBtn->setFont(Theme::font(12, QFont::DemiBold));
    m_upgradeBtn->setFont(Theme::font(12, QFont::DemiBold));
    m_fontLabel->setFont(Theme::font(12, QFont::DemiBold));
    m_sizeLabel->setFont(Theme::font(12, QFont::DemiBold));
    m_launchModeLabel->setFont(Theme::font(12, QFont::DemiBold));
    m_launchAtLoginCheck->setFont(Theme::font(13, QFont::DemiBold));
    m_fontCombo->setFont(Theme::font(13, QFont::Normal));
    m_launchModeCombo->setFont(Theme::font(13, QFont::Normal));
    m_fontSizeSpin->setFont(Theme::font(13, QFont::Normal));
    m_resetBtn->setFont(Theme::font(13, QFont::DemiBold));
    m_doneBtn->setFont(Theme::font(13, QFont::DemiBold));
    // The preview label reflects the configured font family & size without extra offset ambiguity:
    // use Theme::font(13) so users immediately see the scaled result.
    m_previewLabel->setFont(Theme::font(13, QFont::Normal));
    // Combo popup view font follows the combo font; keep item heights comfortable.
    if (m_fontCombo->view()) m_fontCombo->view()->setFont(Theme::font(13, QFont::Normal));
    if (auto *spin = dynamic_cast<FlatSpinBox *>(m_fontSizeSpin)) spin->refreshLineEdit();
}

void SettingsOverlay::refreshFonts()
{
    refreshFontsInternal();
    relayout();
}

void SettingsOverlay::ensureFontCandidates()
{
    if (m_fontCandidatesLoaded) return;
    m_fontCandidatesLoaded = true;

    const QStringList candidates = {
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("微软雅黑"),
        QStringLiteral("DengXian"),
        QStringLiteral("等线"),
        QStringLiteral("SimHei"),
        QStringLiteral("黑体"),
        QStringLiteral("SimSun"),
        QStringLiteral("宋体"),
        QStringLiteral("KaiTi"),
        QStringLiteral("楷体"),
        QStringLiteral("FangSong"),
        QStringLiteral("仿宋"),
        QStringLiteral("Segoe UI"),
        QStringLiteral("Consolas"),
        QStringLiteral("Cascadia Mono"),
        QStringLiteral("Arial")
    };
    const QStringList installed = QFontDatabase().families();
    for (const QString &family : candidates) {
        bool installedMatch = false;
        for (const QString &name : installed) {
            if (name.compare(family, Qt::CaseInsensitive) == 0) {
                installedMatch = true;
                break;
            }
        }
        if (!installedMatch) continue;
        bool duplicate = false;
        for (int i = 0; i < m_fontCombo->count(); ++i) {
            if (m_fontCombo->itemData(i).toString().compare(family, Qt::CaseInsensitive) == 0) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) m_fontCombo->addItem(family, family);
    }
}

void SettingsOverlay::open(const QString &fontFamily, int fontSize, bool launchAtLogin,
                           bool singleClickLaunch, bool autoCheckUpdate)
{
    m_loading = true;
    ensureFontCandidates();
    int idx = m_fontCombo->findData(fontFamily);
    if (idx < 0 && !fontFamily.trimmed().isEmpty()) {
        m_fontCombo->addItem(fontFamily, fontFamily);
        idx = m_fontCombo->count() - 1;
    }
    m_fontCombo->setCurrentIndex(qMax(0, idx));
    m_fontSizeSpin->setValue(qBound(10, fontSize, 20));
    m_launchModeCombo->setCurrentIndex(singleClickLaunch ? 1 : 0);
    m_launchAtLoginCheck->setChecked(launchAtLogin);
    m_autoCheckUpdateCheck->setChecked(autoCheckUpdate);
    refreshFontsInternal();
    m_loading = false;

    m_open = true;
    raise();
    show();
    relayout();
    m_fontCombo->setFocus(Qt::OtherFocusReason);
}

void SettingsOverlay::setLaunchAtLoginChecked(bool checked)
{
    QSignalBlocker blocker(m_launchAtLoginCheck);
    m_launchAtLoginCheck->setChecked(checked);
}

void SettingsOverlay::setAutoCheckUpdateChecked(bool checked)
{
    QSignalBlocker blocker(m_autoCheckUpdateCheck);
    m_autoCheckUpdateCheck->setChecked(checked);
}

void SettingsOverlay::setUpdateStatus(const QString &text, bool busy, bool canUpgrade)
{
    m_updateStatusLabel->setText(text);
    m_updateStatusLabel->setToolTip(text);
    m_checkUpdateBtn->setEnabled(!busy);
    m_upgradeBtn->setVisible(canUpgrade);
    m_upgradeBtn->setEnabled(!busy);
    relayout();
}

void SettingsOverlay::closeOverlay()
{
    if (!m_open && !isVisible()) return;
    m_open = false;
    hide();
    if (parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
    emit closed();
}

void SettingsOverlay::relayout()
{
    if (!m_card) return;
    if (m_card->layout()) m_card->layout()->activate();
    m_card->adjustSize();
    const int x = (width() - m_card->width()) / 2;
    const int y = (height() - m_card->height()) / 2;
    m_card->move(qMax(0, x), qMax(0, y));
}

void SettingsOverlay::emitCurrentSettings()
{
    if (m_loading) return;
    m_previewLabel->setFont(Theme::font(13, QFont::Normal));
    const QString family = m_fontCombo->currentData().toString();
    const int size = m_fontSizeSpin->value();
    emit settingsChanged(family, size);
    relayout();
}

void SettingsOverlay::resetToDefaults()
{
    m_loading = true;
    m_fontCombo->setCurrentIndex(0);
    m_fontSizeSpin->setValue(12);
    const bool resetLaunchMode = m_launchModeCombo->currentIndex() != 0;
    m_launchModeCombo->setCurrentIndex(0);
    const bool disableLaunchAtLogin = m_launchAtLoginCheck->isChecked();
    m_launchAtLoginCheck->setChecked(false);
    const bool enableAutoUpdate = !m_autoCheckUpdateCheck->isChecked();
    m_autoCheckUpdateCheck->setChecked(true);
    m_loading = false;
    emitCurrentSettings();
    if (resetLaunchMode) emit launchModeRequested(false);
    if (disableLaunchAtLogin) emit launchAtLoginRequested(false);
    if (enableAutoUpdate) emit autoUpdateCheckRequested(true);
}

void SettingsOverlay::focusNextChildInOverlay(bool forward)
{
    QList<QWidget *> order = QList<QWidget *>()
                             << m_closeBtn << m_fontCombo << m_fontSizeSpin
                             << m_launchModeCombo << m_launchAtLoginCheck << m_autoCheckUpdateCheck
                             << m_checkUpdateBtn;
    if (m_upgradeBtn->isVisible()) order << m_upgradeBtn;
    order << m_resetBtn << m_doneBtn;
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

bool SettingsOverlay::eventFilter(QObject *watched, QEvent *event)
{
    QWidget *w = qobject_cast<QWidget *>(watched);
    if (event->type() == QEvent::KeyPress && w && (w == this || isAncestorOf(w))) {
        // Let popup widgets (such as the font combo dropdown) handle their own keys.
        if (!QApplication::activePopupWidget()) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Tab) {
                focusNextChildInOverlay(true);
                return true;
            }
            if (ke->key() == Qt::Key_Backtab) {
                focusNextChildInOverlay(false);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SettingsOverlay::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        closeOverlay();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        QWidget *fw = QApplication::focusWidget();
        if (!fw) fw = focusWidget();
        if (fw == m_fontCombo || (fw && m_fontCombo->isAncestorOf(fw))) {
            QWidget::keyPressEvent(event);
            return;
        }
        // Buttons that bubble Enter up (QToolButton, QCheckBox) toggle/click in place
        // instead of closing the dialog. QPushButton with autoDefault handles Enter itself.
        if (auto *btn = qobject_cast<QAbstractButton *>(fw)) {
            btn->click();
            event->accept();
            return;
        }
        closeOverlay();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void SettingsOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.fillRect(rect(), c.scrim);
}

void SettingsOverlay::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayout();
}
