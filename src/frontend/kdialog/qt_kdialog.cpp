#include "qt_kdialog.hpp"

#include "buttons.h"
#include "error.h"
#include "ipc.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cstring>

namespace {

constexpr auto kDialogExecutable = "/usr/bin/kdialog";
constexpr auto kDialogTitle = "AMD 3D V-Cache Performance Optimizer Control";
constexpr auto kConfigTitle = "Configure Service";
constexpr auto kDevTitle = "X3D Toggle — Dev Mode";
constexpr int kDialogDeadlineMs = 120 * 1000;
constexpr int kForcedExitMs = 2 * 1000;
constexpr qsizetype kMaximumOutputBytes = 512;

extern "C" int kdialogBoundedSocketRequest(void *context, const char *command,
                                           char *response,
                                           size_t response_size) {
  (void)context;
  return ipc_socket_request(command, response, response_size, IPC_IO_TIMEOUT_MS,
                            IPC_REQUEST_NO_RECOVERY | IPC_REQUEST_QUIET);
}

QString boundedText(const char *value, qsizetype maximum = 96) {
  if (!value || maximum <= 0)
    return {};

  QString text = QString::fromUtf8(value);
  QString safe;
  safe.reserve(qMin(text.size(), maximum));
  for (const QChar character : text) {
    if (safe.size() >= maximum)
      break;
    const ushort code = character.unicode();
    const bool control = code < 0x20 || code == 0x7f;
    const bool markup = character == QLatin1Char('<') ||
                        character == QLatin1Char('>') ||
                        character == QLatin1Char('&');
    safe.append(control || markup ? QLatin1Char(' ') : character);
  }
  return safe.simplified();
}

QString modeLabel(const char *id) {
  const QString mode = QString::fromLatin1(id ? id : "").toLower();
  if (mode == QStringLiteral("cache"))
    return QStringLiteral("🐇 Rabbit Mode (Gaming/Low Latency - CCD0)");
  if (mode == QStringLiteral("frequency"))
    return QStringLiteral("🐆 Cheetah Mode (LLM/Raw Compute - CCD1)");
  if (mode == QStringLiteral("dual"))
    return QStringLiteral("🐻 Bear Mode (Dual CCD / Full Throughput)");
  if (mode == QStringLiteral("auto"))
    return QStringLiteral(
        "🦌 Elk Mode (Default Scheduler/Disable Automation)");
  if (mode == QStringLiteral("default"))
    return QStringLiteral(
        "🫎 Moose Mode (Restore Default Runtime Profile)");
  return boundedText(id, 48);
}

int modeOrder(const QString &itemId) {
  if (itemId == QStringLiteral("cache"))
    return 0;
  if (itemId == QStringLiteral("frequency"))
    return 1;
  if (itemId == QStringLiteral("dual"))
    return 2;
  if (itemId == QStringLiteral("auto"))
    return 3;
  if (itemId == QStringLiteral("default"))
    return 4;
  return 10;
}

bool currentModeMatches(const QString &itemId, const QString &reportedMode) {
  const QString reported = reportedMode.toLower();
  if (reported == QStringLiteral("active") ||
      reported == QStringLiteral("cppc") ||
      reported == QStringLiteral("auto"))
    return itemId == QStringLiteral("auto");
  if (reported.contains(QStringLiteral("frequency")))
    return itemId == QStringLiteral("frequency");
  if (reported.contains(QStringLiteral("dual")))
    return itemId == QStringLiteral("dual");
  if (reported.contains(QStringLiteral("cache")))
    return itemId == QStringLiteral("cache");
  return itemId == reported;
}

QString actionResultText(int result) {
  if (result == ERR_SUCCESS)
    return QStringLiteral("The action completed successfully.");
  if (result == ERR_UNCERTAIN || result == ERR_TIMEOUT)
    return QStringLiteral(
        "The outcome is uncertain. The action was not retried.");
  if (result == ERR_PERMISSION || result == ERR_POLKIT)
    return QStringLiteral("The action was not authorized.");
  if (result == ERR_UNSUPPORTED)
    return QStringLiteral("The requested action is not available.");
  return QStringLiteral("The action failed (error %1).").arg(-result);
}

int parseBoundedInt(const QString &text, int minimum, int maximum, bool *ok) {
  bool parsed_ok = false;
  const int value = text.trimmed().toInt(&parsed_ok, 10);
  if (!parsed_ok || value < minimum || value > maximum) {
    if (ok)
      *ok = false;
    return minimum;
  }
  if (ok)
    *ok = true;
  return value;
}

} // namespace

namespace kdialog_surface {

QStringList dialogIconArguments() {
  QStringList args;
  static const QString kKDialogDesktop =
      QStringLiteral("/usr/share/applications/x3d-toggle-kdialog.desktop");
  static const QString kMainDesktop =
      QStringLiteral("/usr/share/applications/x3d-toggle.desktop");
  if (QFileInfo::exists(kKDialogDesktop))
    args << QStringLiteral("--desktopfile")
         << QStringLiteral("x3d-toggle-kdialog");
  else if (QFileInfo::exists(kMainDesktop))
    args << QStringLiteral("--desktopfile") << QStringLiteral("x3d-toggle");
  else
    args << QStringLiteral("--desktopfile")
         << QStringLiteral("x3d-toggle-kdialog");

  static const QString kThemeHeroIconPath = QStringLiteral(
      "/usr/share/icons/hicolor/256x256/apps/x3d-toggle-hero.png");
  static const QString kHeroIcon =
      QStringLiteral("/usr/share/x3d-toggle/hero.png");
  static const QString kFallbackIcon =
      QStringLiteral("/usr/share/pixmaps/logo.png");
  if (QFileInfo::exists(kThemeHeroIconPath))
    args << QStringLiteral("--icon") << QStringLiteral("x3d-toggle-hero");
  else if (QFileInfo::exists(kHeroIcon))
    args << QStringLiteral("--icon") << kHeroIcon;
  else if (QFileInfo::exists(kFallbackIcon))
    args << QStringLiteral("--icon") << kFallbackIcon;
  return args;
}

Controller::Controller(modelREQUEST request, void *context) {
  const modelREQUEST selected_request =
      request ? request : kdialogBoundedSocketRequest;
  model_init(&model_, selected_request, request ? context : nullptr);
  cards_init(&registry_);
}

Controller::~Controller() { cards_shutdown(&registry_); }

bool Controller::refresh() {
  modelSTATE candidate = model_;
  char response[MODEL_RESPONSE] = {};
  int result = model_send(&candidate, "STATUS", response, sizeof(response));
  if (result == ERR_SUCCESS)
    result = model_parse_status(&candidate, response);
  if (result != ERR_SUCCESS || !candidate.connected) {
    stale_ = has_last_known_state_;
    return false;
  }

  model_ = candidate;
  has_last_known_state_ = true;
  stale_ = false;
  return true;
}

void Controller::refreshExtended() {
  if (stale_ || !model_.connected)
    return;
  char response[MODEL_RESPONSE] = {};
  if (model_send(&model_, "POLICY_STATUS", response, sizeof(response)) ==
      ERR_SUCCESS) {
    (void)model_parse_policy(&model_, response);
  }
  char debug_val[32] = {};
  if (model_send(&model_, "GET_CONFIG DEBUG_ENABLE", debug_val,
                 sizeof(debug_val)) == ERR_SUCCESS) {
    int enabled = 0;
    if (ipc_decode_bool(debug_val, &enabled))
      debug_enabled_ = enabled;
  }
}

QString Controller::friendlyMode() const {
  const QString raw = boundedText(model_.vcache, 32);
  const QString lower = raw.toLower();
  if (lower.contains(QStringLiteral("dual")))
    return QStringLiteral("🐻 Bear");
  if (lower.contains(QStringLiteral("cache")))
    return QStringLiteral("🐇 Rabbit");
  if (lower.contains(QStringLiteral("frequency")))
    return QStringLiteral("🐆 Cheetah");
  if (lower == QStringLiteral("auto") || lower == QStringLiteral("active") ||
      lower == QStringLiteral("cppc"))
    return QStringLiteral("🦌 Elk");
  if (lower == QStringLiteral("default"))
    return QStringLiteral("🫎 Moose");
  return raw.isEmpty() ? QStringLiteral("Unknown") : raw;
}

QString Controller::loggingLabel() const {
  return debug_enabled_ ? QStringLiteral("Debug") : QStringLiteral("Off");
}

Controller::ServiceConfig Controller::loadConfig() const {
  ServiceConfig cfg;
  char val[64] = {};
  if (model_send(&model_, "GET_CONFIG POLLING_INTERVAL", val, sizeof(val)) ==
      ERR_SUCCESS) {
    bool ok = false;
    int parsed = parseBoundedInt(QString::fromUtf8(val), 1, 10, &ok);
    if (ok)
      cfg.pollingInterval = parsed;
  }
  val[0] = '\0';
  if (model_send(&model_, "GET_CONFIG LOAD_THRESHOLD", val, sizeof(val)) ==
      ERR_SUCCESS) {
    bool ok = false;
    int parsed = parseBoundedInt(QString::fromUtf8(val), 10, 90, &ok);
    if (ok)
      cfg.loadThreshold = parsed;
  }
  val[0] = '\0';
  if (model_send(&model_, "GET_CONFIG DETECTION_LEVEL", val, sizeof(val)) ==
      ERR_SUCCESS) {
    bool ok = false;
    int parsed = parseBoundedInt(QString::fromUtf8(val), 1, 2, &ok);
    if (ok)
      cfg.detectionLevel = parsed;
  }
  val[0] = '\0';
  if (model_send(&model_, "GET_CONFIG DEBUG_ENABLE", val, sizeof(val)) ==
      ERR_SUCCESS) {
    int enabled = 0;
    if (ipc_decode_bool(val, &enabled))
      cfg.debugEnable = enabled;
  } else {
    cfg.debugEnable = debug_enabled_;
  }
  val[0] = '\0';
  if (model_send(&model_, "GET_CONFIG DEFAULT_LAUNCH", val, sizeof(val)) ==
      ERR_SUCCESS) {
    const QString parsed = QString::fromUtf8(val).trimmed().toLower();
    if (parsed == QStringLiteral("ux") || parsed == QStringLiteral("gui"))
      cfg.defaultLaunch = parsed;
  }
  return cfg;
}

int Controller::applyConfig(const ServiceConfig &cfg) {
  if (stale_)
    return ERR_IPC;
  if (cfg.pollingInterval < 1 || cfg.pollingInterval > 10 ||
      cfg.loadThreshold < 10 || cfg.loadThreshold > 90 ||
      (cfg.detectionLevel != 1 && cfg.detectionLevel != 2) ||
      (cfg.debugEnable != 0 && cfg.debugEnable != 1))
    return ERR_INVALID_ARGS;

  const QString launch =
      (cfg.defaultLaunch == QStringLiteral("gui"))
          ? QStringLiteral("gui")
          : QStringLiteral("ux");
  const QStringList commands = {
      QStringLiteral("SET_CONFIG POLLING_INTERVAL %1").arg(cfg.pollingInterval),
      QStringLiteral("SET_CONFIG LOAD_THRESHOLD %1").arg(cfg.loadThreshold),
      QStringLiteral("SET_CONFIG DETECTION_LEVEL %1").arg(cfg.detectionLevel),
      QStringLiteral("SET_CONFIG DEBUG_ENABLE %1").arg(cfg.debugEnable),
      QStringLiteral("SET_CONFIG DEFAULT_LAUNCH %1").arg(launch),
      QStringLiteral("CONFIG_SYNC"),
  };

  for (const QString &cmd : commands) {
    const QByteArray bytes = cmd.toUtf8();
    char response[MODEL_RESPONSE] = {};
    int rc = model_send(&model_, bytes.constData(), response, sizeof(response));
    if (rc != ERR_SUCCESS)
      return rc;
  }
  debug_enabled_ = cfg.debugEnable;
  return ERR_SUCCESS;
}

int Controller::runDevAction(const QString &action, QString *detailOut) {
  if (detailOut)
    detailOut->clear();
  if (stale_)
    return ERR_IPC;

  if (action == QStringLiteral("dev:observer")) {
    const buttonSPEC *debug_btn = button_find("debug");
    if (!debug_btn || !debug_btn->backend_ready)
      return ERR_UNSUPPORTED;
    int rc = button_execute(debug_btn, &model_, 0, 0);
    if (rc == ERR_SUCCESS && detailOut)
      *detailOut = QStringLiteral("Real-Time Observer launched.");
    return rc;
  }

  if (action == QStringLiteral("dev:latency_report")) {
    char response[MODEL_RESPONSE] = {};
    int rc = model_send(&model_, "GET_SWITCH_LATENCY", response,
                        sizeof(response));
    if (rc == ERR_SUCCESS && detailOut)
      *detailOut = QStringLiteral("Switch Latency:\n%1")
                       .arg(boundedText(response, 256));
    return rc;
  }

  if (action == QStringLiteral("dev:dry_run")) {
    char response[MODEL_RESPONSE] = {};
    int rc = model_send(&model_, "DRY_RUN mode cache", response,
                        sizeof(response));
    if (rc == ERR_SUCCESS && detailOut)
      *detailOut = QStringLiteral("Dry-Run (mode cache):\n%1")
                       .arg(boundedText(response, 384));
    return rc;
  }

  return ERR_SYNTAX;
}

Controller::Choices Controller::availableChoices() const {
  Choices choices;
  if (stale_) {
    choices_.clear();
    return choices;
  }
  const cardSPEC *switcher = cards_find(&registry_, "quick-mode-switcher");
  if (switcher) {
    std::array<cardVALUE, CARD_MAX_VALUES> values{};
    size_t value_count = 0;
    if (cards_populate(switcher, &model_, values.data(), values.size(),
                       &value_count) == ERR_SUCCESS) {
      const QString reported = boundedText(model_.vcache, 32);
      Choices mode_choices;
      for (size_t index = 0; index < value_count; ++index) {
        const cardITEM &item = switcher->items[index];
        const cardVALUE &value = values[index];
        if (!value.visible || !value.enabled || !item.backend_ready ||
            !item.id || !item.apply_command)
          continue;
        const QString item_id = boundedText(item.id, CARD_ID_MAX);
        mode_choices.append({QStringLiteral("mode:%1").arg(item_id),
                             modeLabel(item.id), switcher, &item, nullptr,
                             false, currentModeMatches(item_id, reported)});
      }
      std::stable_sort(mode_choices.begin(), mode_choices.end(),
                       [](const Choice &a, const Choice &b) {
                         const QString ida = a.tag.mid(5);
                         const QString idb = b.tag.mid(5);
                         return modeOrder(ida) < modeOrder(idb);
                       });
      choices.append(mode_choices);
    }
  }

  choices.append({QStringLiteral("action:restart_service"),
                  QStringLiteral("🔄 Restart/Enable Automation Service"),
                  nullptr, nullptr, nullptr, false, false});
  choices.append({QStringLiteral("action:configure_service"),
                  QStringLiteral("⚙️ Configure Service & Default UI"), nullptr,
                  nullptr, nullptr, false, false});

  const buttonSPEC *reset = button_find("reset");
  if (reset && reset->backend_ready && reset->kind != BUTTON_UNSUPPORTED)
    choices.append({QStringLiteral("button:reset"),
                    QStringLiteral("🐘 Restore Hardware Defaults"), nullptr,
                    nullptr, reset, reset->confirm_required != 0, false});

  if (model_.dev_enabled != 0)
    choices.append({QStringLiteral("action:developer_tools"),
                    QStringLiteral("🛠️ Dev Mode - Use at own risk"), nullptr,
                    nullptr, nullptr, false, false});

  choices_.clear();
  for (const Choice &choice : choices)
    if (!choice.tag.isEmpty() && choice.tag.size() <= 96)
      choices_.append(choice);
  return choices_;
}

QString Controller::statusText() const {
  const QString hw = friendlyMode();
  QString svc = boundedText(model_.service, 32);
  if (svc.isEmpty())
    svc = QStringLiteral("STOPPED");
  const QString log = loggingLabel();
  return QStringLiteral(
             "Hardware: <font color='#3daee9'><b>%1</b></font>"
             " | Service: <font color='#1cdc9a'><b>%2</b></font>"
             " | Logging: <font color='#ffcc66'><b>%3</b></font>")
      .arg(hw, svc, log);
}

QStringList Controller::menuArguments() const {
  const Choices choices = availableChoices();
  QString prompt = statusText();
  if (stale_)
    prompt.append(
        QStringLiteral("<br>IPC unavailable — showing last-known state."));
  prompt.append(QStringLiteral("<br><br>Select Mode:"));

  QStringList arguments{QStringLiteral("--title"),
                        QString::fromLatin1(kDialogTitle),
                        QStringLiteral("--radiolist"), prompt};
  for (const Choice &choice : choices) {
    arguments.append(choice.tag);
    arguments.append(choice.label.left(160));
    arguments.append(choice.selected ? QStringLiteral("on")
                                     : QStringLiteral("off"));
  }
  return arguments;
}

const Controller::Choice *
Controller::findChoice(const QString &selection) const {
  availableChoices();
  for (const Choice &choice : choices_)
    if (choice.tag == selection)
      return &choice;
  return nullptr;
}

bool Controller::requiresConfirmation(const QString &selection) const {
  const Choice *choice = findChoice(selection);
  return choice && choice->confirmation;
}

int Controller::apply(const QString &selection, bool confirmed) {
  if (stale_)
    return ERR_IPC;
  const Choice *choice = findChoice(selection);
  if (!choice)
    return ERR_SYNTAX;
  if (choice->confirmation && !confirmed)
    return ERR_PERMISSION;
  if (selection == QStringLiteral("action:restart_service")) {
    char response[MODEL_RESPONSE] = {};
    return model_send(&model_, "SERVICE_WAKE", response, sizeof(response));
  }
  if (choice->card && choice->item)
    return cards_apply_item(choice->card, choice->item, &model_, nullptr,
                            confirmed);
  if (choice->button)
    return button_execute(choice->button, &model_, 0, confirmed);
  return ERR_SYNTAX;
}

const modelSTATE &Controller::model() const { return model_; }

bool Controller::stale() const { return stale_; }

bool Controller::hasLastKnownState() const { return has_last_known_state_; }

size_t Controller::cardCount() const { return cards_count(&registry_); }

Runner::Runner(QObject *parent) : QObject(parent) {
  process_.setProgram(QString::fromLatin1(kDialogExecutable));
  process_.setProcessChannelMode(QProcess::SeparateChannels);
  deadline_.setSingleShot(true);
  forced_exit_.setSingleShot(true);

  connect(&process_, &QProcess::readyReadStandardOutput, this,
          &Runner::readAvailableOutput);
  connect(&process_, &QProcess::finished, this,
          [this](int code, QProcess::ExitStatus status) {
            finishDialog(code, status);
          });
  connect(&process_, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart)
              return;
            failed_ = true;
            deadline_.stop();
            quit(1);
          });
  connect(&deadline_, &QTimer::timeout, this, &Runner::terminateDialog);
  connect(&forced_exit_, &QTimer::timeout, this, [this] {
    if (process_.state() != QProcess::NotRunning)
      process_.kill();
    quit(2);
  });
}

Runner::~Runner() {
  if (process_.state() != QProcess::NotRunning)
    process_.kill();
}

void Runner::start() {
  if (!controller_.refresh()) {
    showResult(QStringLiteral("Runtime unavailable"),
               QStringLiteral(
                   "X3D Toggle is offline; no hardware action was sent."),
               1);
    return;
  }
  controller_.refreshExtended();
  QTimer::singleShot(0, this, &Runner::startMenu);
}

void Runner::startMenu() {
  startDialog(DialogStage::Menu, controller_.menuArguments());
}

void Runner::startConfirmation(const QString &selection) {
  pending_selection_ = selection;
  startDialog(
      DialogStage::Confirmation,
      {QStringLiteral("--title"), QString::fromLatin1(kDialogTitle),
       QStringLiteral("--yesno"),
       QStringLiteral("Restore hardware defaults through runtime IPC?"),
       QStringLiteral("--defaultno")});
}

void Runner::startConfigPoll() {
  startDialog(
      DialogStage::ConfigPoll,
      {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
       QStringLiteral("--inputbox"),
       QStringLiteral("Poll interval (seconds) - 1..10"),
       QString::number(pending_config_.pollingInterval)});
}

void Runner::startConfigLoad() {
  startDialog(
      DialogStage::ConfigLoad,
      {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
       QStringLiteral("--inputbox"),
       QStringLiteral("Compute load threshold (percent) - 10..90"),
       QString::number(pending_config_.loadThreshold)});
}

void Runner::startConfigDetection() {
  const QString def = pending_config_.detectionLevel == 1
                          ? QStringLiteral("Strict (1)")
                          : QStringLiteral("Loose (2)");
  startDialog(
      DialogStage::ConfigDetection,
      {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
       QStringLiteral("--combobox"), QStringLiteral("Game detection mode"),
       QStringLiteral("Strict (1)"), QStringLiteral("Loose (2)"),
       QStringLiteral("--default"), def});
}

void Runner::startConfigLogging() {
  const QString def = pending_config_.debugEnable
                          ? QStringLiteral("Debug (verbose journal)")
                          : QStringLiteral("Off (default)");
  startDialog(
      DialogStage::ConfigLogging,
      {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
       QStringLiteral("--combobox"), QStringLiteral("Debug logging"),
       QStringLiteral("Off (default)"),
       QStringLiteral("Debug (verbose journal)"), QStringLiteral("--default"),
       def});
}

void Runner::startConfigLaunch() {
  const QString def =
      (pending_config_.defaultLaunch == QStringLiteral("gui"))
          ? QStringLiteral("Simple GUI (KDialog / Zenity)")
          : QStringLiteral("Advanced UX (GTK4 / Qt6)");
  startDialog(
      DialogStage::ConfigLaunch,
      {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
       QStringLiteral("--combobox"),
       QStringLiteral("Default interface launched by x3d-toggle"),
       QStringLiteral("Advanced UX (GTK4 / Qt6)"),
       QStringLiteral("Simple GUI (KDialog / Zenity)"),
       QStringLiteral("--default"), def});
}

void Runner::startConfigConfirm() {
  const QString det = pending_config_.detectionLevel == 1
                          ? QStringLiteral("Strict (1)")
                          : QStringLiteral("Loose (2)");
  const QString log = pending_config_.debugEnable
                          ? QStringLiteral("Debug")
                          : QStringLiteral("Off");
  const QString ui =
      (pending_config_.defaultLaunch == QStringLiteral("gui"))
          ? QStringLiteral("Simple GUI (KDialog / Zenity)")
          : QStringLiteral("Advanced UX (GTK4 / Qt6)");
  const QString summary =
      QStringLiteral("Poll interval: %1s\n"
                     "Compute threshold: %2%\n"
                     "Game detection mode: %3\n"
                     "Debug logging: %4\n"
                     "Default CLI interface: %5\n\n"
                     "Apply changes?")
          .arg(pending_config_.pollingInterval)
          .arg(pending_config_.loadThreshold)
          .arg(det, log, ui);
  startDialog(DialogStage::ConfigConfirm,
              {QStringLiteral("--title"), QString::fromLatin1(kConfigTitle),
               QStringLiteral("--yesno"), summary});
}

void Runner::startDevConfirm() {
  startDialog(
      DialogStage::DevConfirm,
      {QStringLiteral("--title"), QString::fromLatin1(kDevTitle),
       QStringLiteral("--yesno"),
       QStringLiteral(
           "Developer Mode exposes diagnostic and observer tools. Proceed?"),
       QStringLiteral("--defaultno")});
}

void Runner::startDevMenu() {
  startDialog(
      DialogStage::DevMenu,
      {QStringLiteral("--title"), QString::fromLatin1(kDevTitle),
       QStringLiteral("--radiolist"), QStringLiteral("Developer actions:"),
       QStringLiteral("dev:observer"),
       QStringLiteral("Launch Real-Time Observer"), QStringLiteral("off"),
       QStringLiteral("dev:latency_report"),
       QStringLiteral("Show Last Switch Latency"), QStringLiteral("off"),
       QStringLiteral("dev:dry_run"),
       QStringLiteral("Run Mode Switch Dry-Run"), QStringLiteral("off"),
       QStringLiteral("dev:exit"), QStringLiteral("Exit Developer Mode"),
       QStringLiteral("off")});
}

void Runner::showNoticeAndReturn(const QString &title, const QString &message,
                                 bool isError) {
  startDialog(DialogStage::NoticeReturn,
              {QStringLiteral("--title"), title,
               isError ? QStringLiteral("--error") : QStringLiteral("--msgbox"),
               message});
}

void Runner::showResult(const QString &title, const QString &message,
                        int exitCode) {
  result_exit_code_ = exitCode;
  startDialog(DialogStage::Result,
              {QStringLiteral("--title"), title,
               exitCode == 0 ? QStringLiteral("--msgbox")
                             : QStringLiteral("--error"),
               message});
}

void Runner::startDialog(DialogStage stage, const QStringList &arguments) {
  if (failed_)
    return;
  if (process_.state() != QProcess::NotRunning) {
    quit(1);
    return;
  }
  if (!QFileInfo::exists(QString::fromLatin1(kDialogExecutable)) ||
      !QFileInfo(QString::fromLatin1(kDialogExecutable)).isExecutable()) {
    QTextStream(stderr) << "KDialog is unavailable at "
                        << QString::fromLatin1(kDialogExecutable) << '\n';
    quit(1);
    return;
  }

  QStringList launch_args = dialogIconArguments();
  launch_args.append(arguments);

  stage_ = stage;
  output_.clear();
  output_overflow_ = false;
  timed_out_ = false;
  process_.setArguments(launch_args);
  process_.start(QIODeviceBase::ReadOnly);
  deadline_.start(kDialogDeadlineMs);
}

void Runner::readAvailableOutput() {
  while (process_.bytesAvailable() > 0) {
    const qsizetype room = kMaximumOutputBytes - output_.size();
    if (room <= 0) {
      output_overflow_ = true;
      terminateDialog();
      return;
    }
    output_.append(process_.read(qMin<qint64>(room, 256)));
  }
}

void Runner::finishDialog(int exitCode, QProcess::ExitStatus status) {
  deadline_.stop();
  forced_exit_.stop();
  if (timed_out_ || output_overflow_ || status != QProcess::NormalExit) {
    quit(2);
    return;
  }
  readAvailableOutput();

  const QByteArray selected =
      QByteArray(output_).trimmed().left(kMaximumOutputBytes);
  const QString selection = QString::fromUtf8(selected);

  if (stage_ == DialogStage::Menu) {
    if (exitCode != 0 || selection.isEmpty()) {
      quit(0);
      return;
    }
    if (selection == QStringLiteral("action:configure_service")) {
      pending_config_ = controller_.loadConfig();
      startConfigPoll();
      return;
    }
    if (selection == QStringLiteral("action:developer_tools")) {
      startDevConfirm();
      return;
    }
    if (controller_.requiresConfirmation(selection)) {
      startConfirmation(selection);
      return;
    }
    const int result = controller_.apply(selection, false);
    if (result == ERR_SYNTAX) {
      showResult(QStringLiteral("Invalid selection"),
                 QStringLiteral("KDialog returned an unsupported selection."),
                 1);
      return;
    }
    if (selection == QStringLiteral("action:restart_service")) {
      showResult(
          QString::fromLatin1(kDialogTitle),
          result == ERR_SUCCESS
              ? QStringLiteral("Automation Service resumed and active.")
              : actionResultText(result),
          result == ERR_SUCCESS ? 0 : 1);
      return;
    }
    if (selection.startsWith(QStringLiteral("mode:"))) {
      const QString mode_upper = selection.mid(5).toUpper();
      const QString msg =
          result == ERR_SUCCESS
              ? QStringLiteral("Mode switched to: %1\nHardware Mode Engaged.")
                    .arg(mode_upper)
              : QStringLiteral("<font color='#ff6d00'>%1</font>")
                    .arg(actionResultText(result));
      showResult(QString::fromLatin1(kDialogTitle), msg,
                 result == ERR_SUCCESS ? 0 : 1);
      return;
    }
    showResult(QString::fromLatin1(kDialogTitle), actionResultText(result),
               result == ERR_SUCCESS ? 0 : 1);
    return;
  }

  if (stage_ == DialogStage::Confirmation) {
    if (exitCode != 0) {
      quit(0);
      return;
    }
    const int result = controller_.apply(pending_selection_, true);
    showResult(QString::fromLatin1(kDialogTitle), actionResultText(result),
               result == ERR_SUCCESS ? 0 : 1);
    return;
  }

  if (stage_ == DialogStage::ConfigPoll) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    bool ok = false;
    const int poll = parseBoundedInt(selection, 1, 10, &ok);
    if (!ok) {
      showNoticeAndReturn(QString::fromLatin1(kConfigTitle),
                          QStringLiteral("Invalid polling interval."), true);
      return;
    }
    pending_config_.pollingInterval = poll;
    startConfigLoad();
    return;
  }

  if (stage_ == DialogStage::ConfigLoad) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    bool ok = false;
    const int load = parseBoundedInt(selection, 10, 90, &ok);
    if (!ok) {
      showNoticeAndReturn(QString::fromLatin1(kConfigTitle),
                          QStringLiteral("Invalid compute threshold."), true);
      return;
    }
    pending_config_.loadThreshold = load;
    startConfigDetection();
    return;
  }

  if (stage_ == DialogStage::ConfigDetection) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    pending_config_.detectionLevel =
        selection.contains(QStringLiteral("Strict")) ? 1 : 2;
    startConfigLogging();
    return;
  }

  if (stage_ == DialogStage::ConfigLogging) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    pending_config_.debugEnable =
        selection.contains(QStringLiteral("Debug")) ? 1 : 0;
    startConfigLaunch();
    return;
  }

  if (stage_ == DialogStage::ConfigLaunch) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    pending_config_.defaultLaunch =
        selection.contains(QStringLiteral("Simple GUI"))
            ? QStringLiteral("gui")
            : QStringLiteral("ux");
    startConfigConfirm();
    return;
  }

  if (stage_ == DialogStage::ConfigConfirm) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    const int result = controller_.applyConfig(pending_config_);
    (void)controller_.refresh();
    controller_.refreshExtended();
    if (result == ERR_SUCCESS) {
      showNoticeAndReturn(
          QString::fromLatin1(kConfigTitle),
          QStringLiteral("Configuration saved and runtime service synced."),
          false);
    } else {
      showNoticeAndReturn(QString::fromLatin1(kConfigTitle),
                          actionResultText(result), true);
    }
    return;
  }

  if (stage_ == DialogStage::DevConfirm) {
    if (exitCode != 0) {
      startMenu();
      return;
    }
    startDevMenu();
    return;
  }

  if (stage_ == DialogStage::DevMenu) {
    if (exitCode != 0 || selection.isEmpty() ||
        selection == QStringLiteral("dev:exit")) {
      startMenu();
      return;
    }
    QString detail;
    const int rc = controller_.runDevAction(selection, &detail);
    showNoticeAndReturn(
        QString::fromLatin1(kDevTitle),
        rc == ERR_SUCCESS && !detail.isEmpty() ? detail : actionResultText(rc),
        rc != ERR_SUCCESS);
    return;
  }

  if (stage_ == DialogStage::NoticeReturn) {
    (void)controller_.refresh();
    controller_.refreshExtended();
    startMenu();
    return;
  }

  if (stage_ == DialogStage::Result)
    quit(result_exit_code_);
}

void Runner::terminateDialog() {
  if (process_.state() == QProcess::NotRunning) {
    quit(2);
    return;
  }
  timed_out_ = true;
  process_.kill();
  forced_exit_.start(kForcedExitMs);
}

void Runner::quit(int exitCode) {
  if (QCoreApplication::closingDown())
    return;
  QCoreApplication::exit(exitCode);
}

} // namespace kdialog_surface

#ifndef KDIALOG_HELPER_NO_MAIN
int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  application.setApplicationName(QStringLiteral("x3d-toggle-kdialog"));
  application.setApplicationVersion(QStringLiteral("2.2.0"));

  const QStringList arguments = application.arguments();
  if (arguments.size() == 2 &&
      arguments.at(1) == QStringLiteral("--version")) {
    QTextStream(stdout) << application.applicationVersion() << '\n';
    return 0;
  }
  if (arguments.size() == 2 && arguments.at(1) == QStringLiteral("--help")) {
    QTextStream(stdout)
        << "Usage: x3d-toggle-kdialog [--help|--version]\n";
    return 0;
  }
  if (arguments.size() != 1) {
    QTextStream(stderr) << "x3d-toggle-kdialog accepts no action arguments.\n";
    return 2;
  }

  kdialog_surface::Runner runner;
  runner.start();
  return application.exec();
}
#endif
