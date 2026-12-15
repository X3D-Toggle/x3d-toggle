#pragma once

#include "../lib/controller.hpp"
#include "gpu_telemetry.h"

#include <QDialog>
#include <QVector>

class QComboBox;
class QLabel;
class QStackedWidget;
class QTimer;
class TelemetryCanvas;

enum class TelemetryKind {
    Cpu,
    Gpu,
    Aod,
};

class TelemetryDialog final : public QDialog {
    Q_OBJECT

public:
    explicit TelemetryDialog(Controller *controller,
                             QWidget *parent = nullptr);
    explicit TelemetryDialog(Controller *controller, TelemetryKind kind,
                             const gpuDEVICE *gpu = nullptr,
                             QWidget *parent = nullptr);

private:
    void pollSample();

    Controller *m_controller;
    TelemetryKind m_kind{TelemetryKind::Cpu};
    gpuDEVICE m_gpu{};
    bool m_hasGpu{false};
    QVector<gpuDEVICE> m_gpus;
    QLabel *m_subtitle{nullptr};
    QComboBox *m_cpuScope{nullptr};
    QComboBox *m_gpuSelect{nullptr};
    QComboBox *m_modeSelect{nullptr};
    QStackedWidget *m_stack{nullptr};
    QLabel *m_textView{nullptr};
    TelemetryCanvas *m_canvas{nullptr};
    QTimer *m_timer{nullptr};
};
