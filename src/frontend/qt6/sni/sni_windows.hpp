#pragma once

#include "../lib/controller.hpp"
#include "sni_core.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QWidget>

class QCloseEvent;
class QToolButton;

class SniStandaloneWindow final : public QWidget {
    Q_OBJECT

public:
    SniStandaloneWindow(const QString &title, QWidget *content,
                        QWidget *parent = nullptr);

    bool isPinned() const noexcept { return m_pinned; }
    void setPinned(bool pinned);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QToolButton *m_pinBtn{nullptr};
    bool m_pinned{false};
};

class SniWindowManager final : public QObject {
    Q_OBJECT

public:
    explicit SniWindowManager(Controller *controller, QObject *parent = nullptr);
    ~SniWindowManager() override;

    QWidget *openTarget(sniMENU_ID id, bool developerEnabled);
    QWidget *existingTarget(sniMENU_ID id) const;
    void closeAll();

private:
    QWidget *createTarget(sniMENU_ID id, bool developerEnabled);

    Controller *m_controller{nullptr};
    QHash<int, QPointer<QWidget>> m_windows;
};
