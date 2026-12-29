#include "addgroupoverlay.h"

#include "icondraw.h"
#include "theme.h"

#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QPixmap makeBadgePixmap(const Theme::Colors &c)
{
    QPixmap pm(72, 72);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(c.accentSoft);
    p.drawRect(QRectF(0, 0, 36, 36));
    drawIcon(p, IconId::FolderPlus, QRectF(9, 9, 18, 18), c.accentStrong, 2.0, false);
    return pm;
}

QPixmap makeFolderGlyph(const Theme::Colors &c, int logicalSize, qreal dpr = 2.0)
{
    const int px = static_cast<int>(logicalSize * dpr);
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    drawIcon(p, IconId::FolderSolid, QRectF(0, 0, logicalSize, logicalSize), c.folderFg, 1.8, false);
    return pm;
}

QPixmap makeInfoGlyph(const Theme::Colors &c, int logicalSize, qreal dpr = 2.0)
{
    const int px = static_cast<int>(logicalSize * dpr);
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    drawIcon(p, IconId::Info, QRectF(0, 0, logicalSize, logicalSize), c.text3, 1.8, false);
    return pm;
}

QString defaultGroupNameForDir(const QString &dir)
{
    const QString clean = QDir::cleanPath(QDir(dir).absolutePath());
    return QFileInfo(clean).fileName().left(16).trimmed();
}

} // namespace

AddGroupOverlay::AddGroupOverlay(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("addGroupOverlay"));
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setVisible(false);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("overlayCard"));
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
    titleBox->setSpacing(2);
    m_title = new QLabel(QStringLiteral("添加分组"), m_card);
    m_title->setObjectName(QStringLiteral("overlayTitle"));
    m_title->setFont(Theme::font(15, QFont::DemiBold));
    m_subtitle = new QLabel(QStringLiteral("为分组指定一个映射目录，目录中的文件会自动显示。"), m_card);
    m_subtitle->setObjectName(QStringLiteral("overlaySubtitle"));
    m_subtitle->setFont(Theme::font(12, QFont::Normal));
    m_subtitle->setWordWrap(true);
    titleBox->addWidget(m_title);
    titleBox->addWidget(m_subtitle);
    header->addLayout(titleBox, 1);

    m_closeBtn = new QToolButton(m_card);
    m_closeBtn->setObjectName(QStringLiteral("overlayClose"));
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setIconSize(QSize(14, 14));
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setToolTip(QStringLiteral("关闭"));
    m_closeBtn->setFocusPolicy(Qt::TabFocus);
    header->addWidget(m_closeBtn, 0, Qt::AlignTop);

    main->addLayout(header);
    main->addSpacing(13);

    // Group name
    m_nameLabel = new QLabel(QStringLiteral("分组名称"), m_card);
    m_nameLabel->setObjectName(QStringLiteral("overlayLabel"));
    m_nameLabel->setFont(Theme::font(12, QFont::DemiBold));
    main->addWidget(m_nameLabel);
    main->addSpacing(5);

    m_nameEdit = new QLineEdit(m_card);
    m_nameEdit->setObjectName(QStringLiteral("overlayName"));
    m_nameEdit->setFixedHeight(36);
    m_nameEdit->setMaxLength(16);
    m_nameEdit->setPlaceholderText(QStringLiteral("留空则使用目录名称"));
    m_nameEdit->setFont(Theme::font(13, QFont::Normal));
    m_nameEdit->setClearButtonEnabled(false);
    m_nameEdit->installEventFilter(this);
    main->addWidget(m_nameEdit);
    main->addSpacing(11);

    // Directory
    m_dirLabel = new QLabel(QStringLiteral("映射目录"), m_card);
    m_dirLabel->setObjectName(QStringLiteral("overlayLabel"));
    m_dirLabel->setFont(Theme::font(12, QFont::DemiBold));
    main->addWidget(m_dirLabel);
    main->addSpacing(5);

    m_dirField = new QFrame(m_card);
    m_dirField->setObjectName(QStringLiteral("dirField"));
    m_dirField->setFixedHeight(36);
    auto *dirLayout = new QHBoxLayout(m_dirField);
    dirLayout->setContentsMargins(9, 0, 5, 0);
    dirLayout->setSpacing(7);

    m_dirIcon = new QLabel(m_dirField);
    m_dirIcon->setFixedSize(15, 15);
    m_dirIcon->setAlignment(Qt::AlignCenter);
    dirLayout->addWidget(m_dirIcon);

    m_dirEdit = new QLineEdit(m_dirField);
    m_dirEdit->setObjectName(QStringLiteral("dirEdit"));
    m_dirEdit->setFrame(false);
    m_dirEdit->setPlaceholderText(QStringLiteral("例如：D:\\Apps\\日常工具"));
    m_dirEdit->setFont(Theme::font(13, QFont::Normal));
    m_dirEdit->installEventFilter(this);
    dirLayout->addWidget(m_dirEdit, 1);

    m_pickBtn = new QPushButton(QStringLiteral("选择"), m_dirField);
    m_pickBtn->setObjectName(QStringLiteral("dirPick"));
    m_pickBtn->setFixedHeight(26);
    m_pickBtn->setCursor(Qt::PointingHandCursor);
    m_pickBtn->setFont(Theme::font(12, QFont::DemiBold));
    m_pickBtn->setFocusPolicy(Qt::TabFocus);
    dirLayout->addWidget(m_pickBtn);
    main->addWidget(m_dirField);
    main->addSpacing(10);

    // Hint
    auto *hintRow = new QHBoxLayout;
    hintRow->setContentsMargins(2, 0, 2, 0);
    hintRow->setSpacing(6);
    m_hintIcon = new QLabel(m_card);
    m_hintIcon->setFixedSize(13, 13);
    hintRow->addWidget(m_hintIcon, 0, Qt::AlignTop);
    m_hintText = new QLabel(QStringLiteral("子目录显示为文件夹，双击由系统资源管理器打开。"), m_card);
    m_hintText->setObjectName(QStringLiteral("overlayHint"));
    m_hintText->setFont(Theme::font(12, QFont::Normal));
    m_hintText->setWordWrap(true);
    hintRow->addWidget(m_hintText, 1);
    main->addLayout(hintRow);

    // Error
    m_errorWrap = new QWidget(m_card);
    auto *errorLayout = new QVBoxLayout(m_errorWrap);
    errorLayout->setContentsMargins(0, 9, 0, 0);
    errorLayout->setSpacing(0);
    m_error = new QLabel(m_errorWrap);
    m_error->setObjectName(QStringLiteral("formError"));
    m_error->setFont(Theme::font(12, QFont::Normal));
    m_error->setWordWrap(true);
    errorLayout->addWidget(m_error);
    m_errorWrap->setVisible(false);
    main->addWidget(m_errorWrap);

    main->addSpacing(14);

    // Actions
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    actions->addStretch(1);

    m_cancelBtn = new QPushButton(QStringLiteral("取消"), m_card);
    m_cancelBtn->setObjectName(QStringLiteral("btnCancel"));
    m_cancelBtn->setFixedHeight(34);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->setFont(Theme::font(13, QFont::DemiBold));
    actions->addWidget(m_cancelBtn);

    m_submitBtn = new QPushButton(QStringLiteral("添加分组"), m_card);
    m_submitBtn->setObjectName(QStringLiteral("btnSubmit"));
    m_submitBtn->setFixedHeight(34);
    m_submitBtn->setCursor(Qt::PointingHandCursor);
    m_submitBtn->setFont(Theme::font(13, QFont::DemiBold));
    m_submitBtn->setDefault(true);
    actions->addWidget(m_submitBtn);

    main->addLayout(actions);

    connect(m_closeBtn, &QToolButton::clicked, this, &AddGroupOverlay::closeOverlay);
    connect(m_cancelBtn, &QPushButton::clicked, this, &AddGroupOverlay::closeOverlay);
    connect(m_submitBtn, &QPushButton::clicked, this, &AddGroupOverlay::submit);
    connect(m_pickBtn, &QPushButton::clicked, this, &AddGroupOverlay::pickDirectory);
    connect(m_nameEdit, &QLineEdit::textChanged, this, [this]() { clearError(); });
    connect(m_dirEdit, &QLineEdit::textChanged, this, [this]() { clearError(); });

    applyTheme();
}

void AddGroupOverlay::setExistingNames(const QStringList &names)
{
    m_existingNames = names;
}

void AddGroupOverlay::setInitialDirectory(const QString &path)
{
    m_initialDir = path;
}

void AddGroupOverlay::updateIcons()
{
    const Theme::Colors &c = Theme::colors();
    m_iconBadge->setPixmap(makeBadgePixmap(c));
    m_dirIcon->setPixmap(makeFolderGlyph(c, 15));
    m_hintIcon->setPixmap(makeInfoGlyph(c, 13));
    m_closeBtn->setIcon(makeIcon(IconId::Close, c.text2, 14, false, 2.0));
}

void AddGroupOverlay::applyTheme()
{
    const Theme::Colors &c = Theme::colors();
    updateIcons();

    auto pal = m_nameEdit->palette();
    pal.setColor(QPalette::PlaceholderText, c.text3);
    m_nameEdit->setPalette(pal);
    m_dirEdit->setPalette(pal);

    const QString accentBorder = Theme::css(Theme::alpha(c.accent, 140));
    const QString qss = QStringLiteral(R"(
QFrame#overlayCard {
    background-color: %CARD%;
    border: 1px solid %LINE%;
    border-radius: 0px;
}
QLabel#overlayTitle { color: %TEXT%; background: transparent; }
QLabel#overlaySubtitle { color: %TEXT2%; background: transparent; }
QLabel#overlayLabel { color: %TEXT2%; background: transparent; }
QLabel#overlayHint { color: %TEXT3%; background: transparent; }
QLabel#formError { color: %DANGER%; background-color: %DANGERSOFT%; border-radius: 0px; padding: 7px 9px; }
QLineEdit#overlayName {
    background-color: %WINBG%;
    border: 1px solid %LINESTRONG%;
    border-radius: 0px;
    padding: 0 10px;
    color: %TEXT%;
    selection-background-color: %ACCENTSOFT%;
    selection-color: %TEXT%;
}
QLineEdit#overlayName:focus { background-color: %PANEL%; border: 1px solid %ACCENTBORDER%; }
QFrame#dirField { background-color: %WINBG%; border: 1px solid %LINESTRONG%; border-radius: 0px; }
QFrame#dirField[focused="true"] { background-color: %PANEL%; border: 1px solid %ACCENTBORDER%; }
QLineEdit#dirEdit { background: transparent; border: none; color: %TEXT%; padding: 0; selection-background-color: %ACCENTSOFT%; selection-color: %TEXT%; }
QPushButton#dirPick { background-color: %ACCENTSOFT%; color: %ACCENTSTRONG%; border: none; border-radius: 0px; padding: 0 9px; }
QPushButton#dirPick:hover { background-color: %ACCENTHOVER%; }
QPushButton#btnCancel { background-color: %GROUPBG%; color: %TEXT2%; border: none; border-radius: 0px; padding: 0 15px; }
QPushButton#btnCancel:hover { background-color: %GROUPHOVER%; color: %TEXT%; }
QPushButton#btnSubmit { background-color: %PRIMARY%; color: %PRIMARYTEXT%; border: none; border-radius: 0px; padding: 0 17px; }
QPushButton#btnSubmit:hover { background-color: %PRIMARYHOVER%; }
QToolButton#overlayClose { background: transparent; border: none; border-radius: 0px; }
QToolButton#overlayClose:hover { background-color: %ROWHOVER%; }
)");
    QString s = qss;
    s.replace(QStringLiteral("%CARD%"), Theme::css(c.panel));
    s.replace(QStringLiteral("%LINE%"), Theme::css(c.line));
    s.replace(QStringLiteral("%LINESTRONG%"), Theme::css(c.lineStrong));
    s.replace(QStringLiteral("%TEXT%"), Theme::css(c.text));
    s.replace(QStringLiteral("%TEXT2%"), Theme::css(c.text2));
    s.replace(QStringLiteral("%TEXT3%"), Theme::css(c.text3));
    s.replace(QStringLiteral("%DANGER%"), Theme::css(c.danger));
    s.replace(QStringLiteral("%DANGERSOFT%"), Theme::css(c.dangerSoft));
    s.replace(QStringLiteral("%WINBG%"), Theme::css(c.windowBg));
    s.replace(QStringLiteral("%PANEL%"), Theme::css(c.panel));
    s.replace(QStringLiteral("%ACCENTSOFT%"), Theme::css(c.accentSoft));
    s.replace(QStringLiteral("%ACCENTHOVER%"), Theme::css(Theme::mix(c.accentSoft, c.accent, 0.18)));
    s.replace(QStringLiteral("%ACCENTBORDER%"), accentBorder);
    s.replace(QStringLiteral("%ACCENTSTRONG%"), Theme::css(c.accentStrong));
    s.replace(QStringLiteral("%GROUPBG%"), Theme::css(c.groupBg));
    s.replace(QStringLiteral("%GROUPHOVER%"), Theme::css(c.groupBgHover));
    s.replace(QStringLiteral("%PRIMARY%"), Theme::css(c.primaryBg));
    s.replace(QStringLiteral("%PRIMARYHOVER%"), Theme::css(c.primaryHover));
    s.replace(QStringLiteral("%PRIMARYTEXT%"), Theme::css(c.primaryText));
    s.replace(QStringLiteral("%ROWHOVER%"), Theme::css(c.rowHover));
    setStyleSheet(s);
}

void AddGroupOverlay::focusNextChildInOverlay(bool forward)
{
    QList<QWidget *> order;
    order << m_closeBtn << m_nameEdit << m_dirEdit << m_pickBtn << m_cancelBtn << m_submitBtn;
    QWidget *current = nullptr;
    for (QWidget *w : order) {
        if (w->hasFocus()) {
            current = w;
            break;
        }
    }
    int idx = current ? order.indexOf(current) : -1;
    int next = (idx + (forward ? 1 : -1) + order.size()) % order.size();
    order[next]->setFocus(forward ? Qt::TabFocusReason : Qt::BacktabFocusReason);
}

bool AddGroupOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_nameEdit || watched == m_dirEdit) {
        if (event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Escape) {
                closeOverlay();
                return true;
            }
            if (ke->key() == Qt::Key_Tab) {
                focusNextChildInOverlay(true);
                return true;
            }
            if (ke->key() == Qt::Key_Backtab) {
                focusNextChildInOverlay(false);
                return true;
            }
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
                submit();
                return true;
            }
        }
        if (watched == m_dirEdit && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut))
            setDirFieldFocused(event->type() == QEvent::FocusIn);
    }
    return QWidget::eventFilter(watched, event);
}

void AddGroupOverlay::setDirFieldFocused(bool focused)
{
    if (m_dirField->property("focused").toBool() == focused) return;
    m_dirField->setProperty("focused", focused);
    repolish(m_dirField);
}

void AddGroupOverlay::repolish(QWidget *widget)
{
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void AddGroupOverlay::showError(const QString &message, QWidget *focusTarget)
{
    m_error->setText(message);
    m_errorWrap->setVisible(true);
    relayout();
    if (focusTarget) {
        focusTarget->setFocus(Qt::OtherFocusReason);
        if (focusTarget == m_nameEdit || focusTarget == m_dirEdit)
            static_cast<QLineEdit *>(focusTarget)->setCursorPosition(static_cast<QLineEdit *>(focusTarget)->text().size());
    }
}

void AddGroupOverlay::clearError()
{
    if (!m_errorWrap->isVisible() && m_error->text().isEmpty()) return;
    m_error->clear();
    m_errorWrap->setVisible(false);
    relayout();
}

void AddGroupOverlay::pickDirectory()
{
    QString start = m_dirEdit->text().trimmed();
    if (start.startsWith('"') && start.endsWith('"') && start.size() >= 2)
        start = start.mid(1, start.size() - 2);
    if (start.isEmpty() || !QDir(start).exists())
        start = !m_initialDir.isEmpty() && QDir(m_initialDir).exists() ? m_initialDir : QDir::homePath();

    const QString chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("选择分组映射目录"), start,
                                                             QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!chosen.isEmpty()) {
        m_dirEdit->setText(QDir::toNativeSeparators(chosen));
        if (m_nameEdit->text().trimmed().isEmpty())
            m_nameEdit->setText(defaultGroupNameForDir(chosen));
        m_dirEdit->setFocus();
        m_dirEdit->setCursorPosition(m_dirEdit->text().size());
    }
}

void AddGroupOverlay::submit()
{
    QString name = m_nameEdit->text().trimmed();
    QString dir = m_dirEdit->text().trimmed();
    if (dir.size() >= 2 && dir.startsWith('"') && dir.endsWith('"'))
        dir = dir.mid(1, dir.size() - 2).trimmed();

    if (name.isEmpty() && !dir.isEmpty() && QDir(dir).exists()) {
        const QString derived = defaultGroupNameForDir(dir);
        if (!derived.isEmpty()) {
            m_nameEdit->setText(derived);
            name = derived;
        }
    }
    name.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));

    if (name.isEmpty()) {
        showError(QStringLiteral("请填写分组名称。"), m_nameEdit);
        return;
    }
    for (const QString &existing : m_existingNames) {
        if (existing.compare(name, Qt::CaseInsensitive) == 0) {
            showError(QStringLiteral("已经有同名分组了，换一个名称试试。"), m_nameEdit);
            return;
        }
    }
    if (dir.isEmpty()) {
        showError(QStringLiteral("请选择或填写这个分组的映射目录。"), m_dirEdit);
        return;
    }
    QDir d(dir);
    if (!d.exists()) {
        showError(QStringLiteral("映射目录不存在，请选择已存在的文件夹。"), m_dirEdit);
        return;
    }
    dir = QDir::toNativeSeparators(d.absolutePath());
    const QString finalName = name;
    closeOverlay();
    emit submitted(finalName, dir);
}

void AddGroupOverlay::open()
{
    m_nameEdit->clear();
    m_dirEdit->clear();
    m_error->clear();
    m_errorWrap->setVisible(false);
    setDirFieldFocused(false);
    m_open = true;
    raise();
    show();
    relayout();
    m_nameEdit->setFocus(Qt::OtherFocusReason);
}

void AddGroupOverlay::closeOverlay()
{
    if (!m_open && !isVisible()) return;
    m_open = false;
    hide();
    if (parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void AddGroupOverlay::refreshFonts()
{
    m_title->setFont(Theme::font(15, QFont::DemiBold));
    m_subtitle->setFont(Theme::font(12, QFont::Normal));
    m_nameLabel->setFont(Theme::font(12, QFont::DemiBold));
    m_nameEdit->setFont(Theme::font(13, QFont::Normal));
    m_dirLabel->setFont(Theme::font(12, QFont::DemiBold));
    m_dirEdit->setFont(Theme::font(13, QFont::Normal));
    m_pickBtn->setFont(Theme::font(12, QFont::DemiBold));
    m_hintText->setFont(Theme::font(12, QFont::Normal));
    m_error->setFont(Theme::font(12, QFont::Normal));
    m_cancelBtn->setFont(Theme::font(13, QFont::DemiBold));
    m_submitBtn->setFont(Theme::font(13, QFont::DemiBold));
    relayout();
}

void AddGroupOverlay::relayout()
{
    if (!m_card) return;
    if (m_card->layout()) m_card->layout()->activate();
    m_card->adjustSize();
    const int x = (width() - m_card->width()) / 2;
    const int y = (height() - m_card->height()) / 2;
    m_card->move(qMax(0, x), qMax(0, y));
}

void AddGroupOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.fillRect(rect(), c.scrim);
}

void AddGroupOverlay::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayout();
}
