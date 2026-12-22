#ifndef KDIALOG_QT_KDIALOG_HPP
#define KDIALOG_QT_KDIALOG_HPP

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "buttons.h"
#include "cards.h"
#include "model.h"

namespace kdialog_surface {

QStringList dialogIconArguments();

class Controller final {
public:
  struct ServiceConfig {
    int pollingInterval = 3;
    int loadThreshold = 50;
    int detectionLevel = 2;
    int debugEnable = 0;
    QString defaultLaunch = QStringLiteral("ux");
  };

  explicit Controller(modelREQUEST request = nullptr, void *context = nullptr);
  ~Controller();

  Controller(const Controller &) = delete;
  Controller &operator=(const Controller &) = delete;

  bool refresh();
  void refreshExtended();
  QStringList menuArguments() const;
  bool requiresConfirmation(const QString &selection) const;
  int apply(const QString &selection, bool confirmed);
  ServiceConfig loadConfig() const;
  int applyConfig(const ServiceConfig &cfg);
  int runDevAction(const QString &action, QString *detailOut);

  QString friendlyMode() const;
  QString loggingLabel() const;

  const modelSTATE &model() const;
  bool stale() const;
  bool hasLastKnownState() const;
  size_t cardCount() const;

private:
  struct Choice {
    QString tag;
    QString label;
    const cardSPEC *card = nullptr;
    const cardITEM *item = nullptr;
    const buttonSPEC *button = nullptr;
    bool confirmation = false;
    bool selected = false;
  };

  using Choices = QList<Choice>;

  Choices availableChoices() const;
  QString statusText() const;
  const Choice *findChoice(const QString &selection) const;

  mutable modelSTATE model_{};
  mutable cardREGISTRY registry_{};
  mutable Choices choices_{};
  int debug_enabled_ = 0;
  bool stale_ = false;
  bool has_last_known_state_ = false;
};

class Runner final : public QObject {
  Q_OBJECT

public:
  explicit Runner(QObject *parent = nullptr);
  ~Runner() override;

  void start();

private:
  enum class DialogStage {
    None,
    Menu,
    Confirmation,
    ConfigPoll,
    ConfigLoad,
    ConfigDetection,
    ConfigLogging,
    ConfigLaunch,
    ConfigConfirm,
    DevConfirm,
    DevMenu,
    NoticeReturn,
    Result,
  };

  void startMenu();
  void startConfirmation(const QString &selection);
  void startConfigPoll();
  void startConfigLoad();
  void startConfigDetection();
  void startConfigLogging();
  void startConfigLaunch();
  void startConfigConfirm();
  void startDevConfirm();
  void startDevMenu();
  void showNoticeAndReturn(const QString &title, const QString &message,
                           bool isError);
  void showResult(const QString &title, const QString &message, int exitCode);
  void startDialog(DialogStage stage, const QStringList &arguments);
  void readAvailableOutput();
  void finishDialog(int exitCode, QProcess::ExitStatus status);
  void terminateDialog();
  void quit(int exitCode);

  Controller controller_;
  QProcess process_;
  QTimer deadline_;
  QTimer forced_exit_;
  DialogStage stage_ = DialogStage::None;
  QString pending_selection_;
  Controller::ServiceConfig pending_config_{};
  QByteArray output_;
  bool output_overflow_ = false;
  bool timed_out_ = false;
  bool failed_ = false;
  int result_exit_code_ = 0;
};

} // namespace kdialog_surface

#endif // KDIALOG_QT_KDIALOG_HPP
