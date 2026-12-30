#pragma once

#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSpinBox;
class QToolButton;

class SettingsOverlay : public QWidget {
    Q_OBJECT
public:
    explicit SettingsOverlay(QWidget *parent = nullptr);

    void open(const QString &fontFamily, int fontSize, bool launchAtLogin, bool singleClickLaunch = false,
              bool autoCheckUpdate = true);
    void closeOverlay();
    bool isOpen() const { return m_open; }
    void relayout();
    void refreshFonts();
    void setLaunchAtLoginChecked(bool checked);
    void setAutoCheckUpdateChecked(bool checked);
    void setUpdateStatus(const QString &text, bool busy, bool canUpgrade);

    QComboBox *fontCombo() const { return m_fontCombo; }
    QSpinBox *fontSizeSpin() const { return m_fontSizeSpin; }
    QCheckBox *launchAtLoginCheck() const { return m_launchAtLoginCheck; }
    QComboBox *launchModeCombo() const { return m_launchModeCombo; }
    QCheckBox *autoCheckUpdateCheck() const { return m_autoCheckUpdateCheck; }
    QPushButton *checkUpdateButton() const { return m_checkUpdateBtn; }
    QPushButton *upgradeButton() const { return m_upgradeBtn; }
    QLabel *versionLabel() const { return m_versionLabel; }

signals:
    void settingsChanged(const QString &fontFamily, int fontSize);
    void launchAtLoginRequested(bool enabled);
    void launchModeRequested(bool singleClick);
    void autoUpdateCheckRequested(bool enabled);
    void checkUpdateRequested();
    void upgradeRequested();
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void applyTheme();
    void ensureFontCandidates();
    void focusNextChildInOverlay(bool forward);
    void refreshFontsInternal();
    void emitCurrentSettings();
    void resetToDefaults();

    QFrame *m_card = nullptr;
    QLabel *m_iconBadge = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_fontLabel = nullptr;
    QLabel *m_sizeLabel = nullptr;
    QLabel *m_previewLabel = nullptr;
    QLabel *m_launchModeLabel = nullptr;
    QLabel *m_versionLabel = nullptr;
    QLabel *m_updateStatusLabel = nullptr;
    QCheckBox *m_launchAtLoginCheck = nullptr;
    QCheckBox *m_autoCheckUpdateCheck = nullptr;
    QComboBox *m_fontCombo = nullptr;
    QComboBox *m_launchModeCombo = nullptr;
    QSpinBox *m_fontSizeSpin = nullptr;
    QPushButton *m_resetBtn = nullptr;
    QPushButton *m_checkUpdateBtn = nullptr;
    QPushButton *m_upgradeBtn = nullptr;
    QPushButton *m_doneBtn = nullptr;
    QToolButton *m_closeBtn = nullptr;

    bool m_open = false;
    bool m_loading = false;
    bool m_fontCandidatesLoaded = false;
};
