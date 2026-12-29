#pragma once

#include <QStringList>
#include <QWidget>

class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

class AddGroupOverlay : public QWidget {
    Q_OBJECT
public:
    explicit AddGroupOverlay(QWidget *parent = nullptr);

    void setExistingNames(const QStringList &names);
    void setInitialDirectory(const QString &path);
    void open();
    void closeOverlay();
    bool isOpen() const { return m_open; }
    void relayout();
    void refreshFonts();

signals:
    void submitted(const QString &name, const QString &path);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void applyTheme();
    void showError(const QString &message, QWidget *focusTarget);
    void clearError();
    void setDirFieldFocused(bool focused);
    void submit();
    void pickDirectory();
    void focusNextChildInOverlay(bool forward);
    void repolish(QWidget *widget);
    void updateIcons();

    QFrame *m_card = nullptr;
    QLabel *m_iconBadge = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    QLabel *m_nameLabel = nullptr;
    QLabel *m_dirLabel = nullptr;
    QLabel *m_dirIcon = nullptr;
    QLabel *m_hintIcon = nullptr;
    QLabel *m_hintText = nullptr;
    QWidget *m_errorWrap = nullptr;
    QLabel *m_error = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_dirEdit = nullptr;
    QFrame *m_dirField = nullptr;
    QPushButton *m_pickBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_submitBtn = nullptr;
    QToolButton *m_closeBtn = nullptr;

    QStringList m_existingNames;
    QString m_initialDir;
    bool m_open = false;
};
