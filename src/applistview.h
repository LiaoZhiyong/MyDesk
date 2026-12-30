#pragma once

#include "appstate.h"

#include <QWidget>
#include <memory>

class AppListView : public QWidget {
    Q_OBJECT
public:
    explicit AppListView(AppState *state, QWidget *parent = nullptr);
    ~AppListView() override;

    void setState(AppState *state);
    void configure(const QString &query);
    void reload();
    void selectAppById(const QString &appId);
    void scrollToGroup(const QString &groupId);
    QString selectedKey() const;
    int visibleRowCount() const;
    void clearDoubleClickState();
    void stopLaunchingApp(const QString &appId);
    bool isAppLaunching(const QString &appId) const;

signals:
    void appActivated(const QString &appId);
    void folderActivated(const QString &path, const QString &name);
    void groupToggleRequested(const QString &groupId);
    void groupViewToggleRequested(const QString &groupId);
    void groupsReordered(const QStringList &orderedGroupIds);
    void groupOpenRequested(const QString &groupId);
    void groupDeleteRequested(const QString &groupId);
    void emptyActionRequested(const QString &action);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void enterEvent(QEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
};
