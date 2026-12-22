#pragma once

#include "controller.hpp"

#include <QHash>
#include <QMainWindow>
#include <QPointer>

class Controller;
class PageWidget;
class SniController;
class YcruncherPage;
class QCloseEvent;
class QEvent;
class QHBoxLayout;
class QListWidget;
class QMenu;
class QPushButton;
class QResizeEvent;
class QStackedWidget;
class QStatusBar;
class QTimer;
class QToolButton;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    explicit MainWindow(bool pinned, QWidget *parent = nullptr);
    MainWindow(bool pinned, bool startInTray, QWidget *parent = nullptr);
    ~MainWindow() override;

    SniController *sniController() const noexcept { return m_sni; }
    void raiseMainWindow();
    void togglePopover();
    void requestExplicitExit();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void onRefreshCompleted(int page, int error, const ModelViewState &model,
                            const QVector<CardViewState> &cards);
    void onMutationsCompleted(const QVector<MutationResult> &results);
    void onSelectionRequested(int row);
    void onDirtyChanged(int count);
    void applyCurrent();
    void cancelCurrent();
    void defaultCurrent();

private:
    enum class PendingAction {
        None,
        Navigate,
        Close,
        HideToTray,
    };

    struct PageEntry {
        QString title;
        cardPAGE page;
        PageWidget *widget{nullptr};
        QWidget *customWidget{nullptr};
        bool advanced{false};
        bool developer{false};
        bool ycruncher{false};
    };

    void buildPages();
    void buildMenus();
    void buildSidebar();
    void requestNavigation(int row);
    void navigateTo(int row);
    PageWidget *currentPageWidget() const;
    bool guardCurrentPage(PendingAction action, int destination = -1);
    void completePendingAction();
    void updateActions();
    void updateCapabilityGating(const ModelViewState &model);
    void syncYcruncherGating();
    void showDialog(QDialog *dialog);
    void pollCurrent();
    void openActionDialog(const QString &cardId, const QString &itemId);
    bool reconcilePinnedDesktop(bool enabled);
    void updateResponsiveLayout();

    Controller *m_controller{nullptr};
    SniController *m_sni{nullptr};
    YcruncherPage *m_ycruncherPage{nullptr};
    QWidget *m_body{nullptr};
    QHBoxLayout *m_bodyLayout{nullptr};
    QWidget *m_drawerScrim{nullptr};
    QWidget *m_sidebarPane{nullptr};
    QWidget *m_sidebarActionsBox{nullptr};
    QListWidget *m_sidebar{nullptr};
    QStackedWidget *m_stack{nullptr};
    QToolButton *m_sidebarToggle{nullptr};
    QWidget *m_headerRightSpacer{nullptr};
    QMenu *m_toolsMenu{nullptr};
    QPushButton *m_applyButton{nullptr};
    QPushButton *m_cancelButton{nullptr};
    QPushButton *m_defaultButton{nullptr};
    QTimer *m_pollTimer{nullptr};
    QVector<PageEntry> m_pages;
    QHash<int, int> m_pageRows;
    int m_currentRow{0};
    bool m_changingSelection{false};
    bool m_forceClose{false};
    bool m_sidebarDrawerOpen{false};
    bool m_sidebarOverlay{false};
    PendingAction m_pendingAction{PendingAction::None};
    int m_pendingDestination{-1};
    bool m_pinned{false};
    bool m_pinnedStateKnown{false};
    bool m_startInTray{false};
    bool m_explicitQuit{false};
};
