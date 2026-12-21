#include <Data/Preferences.h>
#include <Data/Session.h>
#include <Interface/ScreenshotRunner.h>
#include <Interface/ShapeWorksStudioApp.h>
#include <Visualization/Lightbox.h>
#include <Visualization/Viewer.h>
#include <Visualization/Visualizer.h>

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QTimer>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#ifdef SW_COVERAGE
extern "C" void __gcov_dump(void);
#endif

namespace shapeworks {

std::unique_ptr<QTemporaryDir> ScreenshotRunner::settings_dir_;

namespace {

// Watchdog deadline, in milliseconds on the steady clock. The watchdog thread exits the process if it
// passes, which covers a main thread that is blocked and can no longer check its own timeout.
std::atomic<long long> watchdog_deadline_ms{0};

long long now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// time allowed for Studio to construct itself before the spec's timeout takes over
constexpr int STARTUP_ALLOWANCE_SECONDS = 120;
// extra time past the spec's timeout before the watchdog fires, so poll() normally reports first
constexpr int WATCHDOG_GRACE_SECONDS = 15;

const QStringList TOP_LEVEL_KEYS = {"name",        "description", "project", "mode",        "preferences",
                                    "orientation_marker", "color_scale", "size", "window_size", "timeout"};

const QStringList MARKER_TYPES = {"medical", "triad", "none"};
const QStringList MARKER_CORNERS = {"upper_right", "lower_right", "lower_left", "upper_left"};

// mode name in the spec -> objectName of the main window's mode action
const QMap<QString, QString> MODE_ACTIONS = {{"data", "action_import_mode"},
                                             {"groom", "action_groom_mode"},
                                             {"optimize", "action_optimize_mode"},
                                             {"analysis", "action_analysis_mode"}};

bool read_size(const QJsonValue& value, QSize& size, QString& error) {
  auto array = value.toArray();
  if (!value.isArray() || array.size() != 2) {
    error = "must be an array [width, height]";
    return false;
  }
  int dims[2];
  for (int i = 0; i < 2; i++) {
    double d = array[i].toDouble(-1);
    if (!array[i].isDouble() || d != static_cast<int>(d) || d < 16 || d > 8192) {
      error = "width and height must be whole numbers from 16 to 8192";
      return false;
    }
    dims[i] = static_cast<int>(d);
  }
  size = QSize(dims[0], dims[1]);
  return true;
}

}  // namespace

//---------------------------------------------------------------------------
bool ScreenshotRunner::requested(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    QString arg(argv[i]);
    if (arg == "--screenshot" || arg.startsWith("--screenshot=")) {
      return true;
    }
  }
  return false;
}

//---------------------------------------------------------------------------
void ScreenshotRunner::prepare_environment() {
  // The image must not depend on the display's pixel density.
  qputenv("QT_SCALE_FACTOR", "1");
  qputenv("QT_FONT_DPI", "96");
  qunsetenv("QT_AUTO_SCREEN_SCALE_FACTOR");
  qunsetenv("QT_SCREEN_SCALE_FACTORS");
  qunsetenv("QT_ENABLE_HIGHDPI_SCALING");
  QCoreApplication::setAttribute(Qt::AA_DisableHighDpiScaling);

  // Throwaway settings: neither read nor write the user's real preferences.
  settings_dir_ = std::make_unique<QTemporaryDir>();
  if (!settings_dir_->isValid()) {
    finish(USAGE_ERROR, "unable to create a temporary settings folder: " + settings_dir_->errorString());
  }
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_->path());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings_dir_->path());
  Preferences::use_ini_format();

  watchdog_deadline_ms = now_ms() + STARTUP_ALLOWANCE_SECONDS * 1000LL;
  std::thread([]() {
    while (now_ms() < watchdog_deadline_ms) {
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    finish(TIMEOUT, "watchdog: Studio stopped responding; giving up");
  }).detach();
}

//---------------------------------------------------------------------------
std::unique_ptr<ScreenshotRunner> ScreenshotRunner::from_command_line(const QStringList& arguments) {
  QCommandLineParser parser;
  parser.setApplicationDescription("ShapeWorks Studio");
  QCommandLineOption screenshot_option("screenshot", "Render the project described by <spec> to a PNG and exit.",
                                       "spec");
  QCommandLineOption output_option("output", "PNG file to write in screenshot mode.", "png");
  parser.addOption(screenshot_option);
  parser.addOption(output_option);

  if (!parser.parse(arguments)) {
    finish(USAGE_ERROR, parser.errorText());
  }
  if (!parser.positionalArguments().isEmpty()) {
    finish(USAGE_ERROR, "unexpected arguments in screenshot mode: " + parser.positionalArguments().join(" "));
  }
  if (!parser.isSet(output_option) || parser.value(output_option).isEmpty()) {
    finish(USAGE_ERROR, "--screenshot requires --output <file.png>");
  }

  auto runner = std::make_unique<ScreenshotRunner>(parser.value(screenshot_option), parser.value(output_option));
  runner->load_spec();
  return runner;
}

//---------------------------------------------------------------------------
ScreenshotRunner::ScreenshotRunner(QString spec_file, QString output_file)
    // resolve now: opening a project may change the working directory
    : spec_file_(QFileInfo(spec_file).absoluteFilePath()), output_file_(QFileInfo(output_file).absoluteFilePath()) {}

//---------------------------------------------------------------------------
void ScreenshotRunner::load_spec() {
  QFile file(spec_file_);
  if (!file.open(QIODevice::ReadOnly)) {
    finish(SPEC_ERROR, "unable to read spec " + spec_file_ + ": " + file.errorString());
  }
  QJsonParseError parse_error;
  auto doc = QJsonDocument::fromJson(file.readAll(), &parse_error);
  if (doc.isNull()) {
    finish(SPEC_ERROR, QString("invalid JSON in %1 at offset %2: %3")
                           .arg(spec_file_)
                           .arg(parse_error.offset)
                           .arg(parse_error.errorString()));
  }
  if (!doc.isObject()) {
    finish(SPEC_ERROR, "spec must be a JSON object: " + spec_file_);
  }
  auto spec = doc.object();
  auto spec_error = [&](const QString& message) { finish(SPEC_ERROR, spec_file_ + ": " + message); };

  for (const auto& key : spec.keys()) {
    if (key == "widget") {
      spec_error("widget capture is not supported yet");
    }
    if (!TOP_LEVEL_KEYS.contains(key)) {
      spec_error("unknown key \"" + key + "\" (known: " + TOP_LEVEL_KEYS.join(", ") + ")");
    }
  }

  project_ = spec.value("project").toString();
  if (project_.isEmpty()) {
    spec_error("\"project\" is required and must be a file name");
  }
  project_ = QFileInfo(project_).absoluteFilePath();

  if (spec.contains("mode")) {
    mode_ = spec.value("mode").toString();
    if (!MODE_ACTIONS.contains(mode_)) {
      spec_error("unknown mode \"" + mode_ + "\" (known: " + QStringList(MODE_ACTIONS.keys()).join(", ") + ")");
    }
  }

  for (const auto& key : {"orientation_marker", "color_scale"}) {
    if (spec.contains(key) && !spec.value(key).isBool()) {
      spec_error(QString("\"%1\" must be true or false").arg(key));
    }
  }
  orientation_marker_ = spec.value("orientation_marker").toBool(false);
  color_scale_ = spec.value("color_scale").toBool(false);

  QString error;
  if (spec.contains("size") && !read_size(spec.value("size"), size_, error)) {
    spec_error("\"size\" " + error);
  }
  if (spec.contains("window_size") && !read_size(spec.value("window_size"), window_size_, error)) {
    spec_error("\"window_size\" " + error);
  }

  if (spec.contains("timeout")) {
    double t = spec.value("timeout").toDouble(-1);
    if (t < 1 || t > 3600) {
      spec_error("\"timeout\" must be a number of seconds from 1 to 3600");
    }
    timeout_seconds_ = static_cast<int>(t);
  }

  if (spec.contains("preferences")) {
    if (!spec.value("preferences").isObject()) {
      spec_error("\"preferences\" must be an object");
    }
    preferences_ = spec.value("preferences").toObject();
    QString pref_error;
    if (!apply_preferences(nullptr, pref_error)) {  // validate only
      spec_error(pref_error);
    }
  }
}

//---------------------------------------------------------------------------
bool ScreenshotRunner::apply_preferences(Preferences* prefs, QString& error) {
  for (auto it = preferences_.begin(); it != preferences_.end(); ++it) {
    const QString& key = it.key();
    const QJsonValue& value = it.value();
    auto expect = [&](bool ok, const QString& what) {
      if (!ok) {
        error = QString("preference \"%1\" must be %2").arg(key, what);
      }
      return ok;
    };

    if (key == "show_bounding_box" || key == "show_scale_bar") {
      if (!expect(value.isBool(), "true or false")) {
        return false;
      }
      if (prefs) {
        key == "show_bounding_box" ? prefs->set_show_bounding_box(value.toBool())
                                   : prefs->set_show_scale_bar(value.toBool());
      }
    } else if (key == "color_scheme" || key == "color_map") {
      double d = value.toDouble(-1);
      if (!expect(value.isDouble() && d >= 0 && d == static_cast<int>(d), "a whole number")) {
        return false;
      }
      if (prefs) {
        key == "color_scheme" ? prefs->set_color_scheme(static_cast<int>(d))
                              : prefs->set_color_map(static_cast<int>(d));
      }
    } else if (key == "orientation_marker_type") {
      int index = MARKER_TYPES.indexOf(value.toString());
      if (!expect(index >= 0, "one of " + MARKER_TYPES.join(", "))) {
        return false;
      }
      if (prefs) {
        prefs->set_orientation_marker_type(static_cast<Preferences::OrientationMarkerType>(index));
      }
    } else if (key == "orientation_marker_corner") {
      int index = MARKER_CORNERS.indexOf(value.toString());
      if (!expect(index >= 0, "one of " + MARKER_CORNERS.join(", "))) {
        return false;
      }
      if (prefs) {
        prefs->set_orientation_marker_corner(static_cast<Preferences::OrientationMarkerCorner>(index));
      }
    } else {
      error = "unknown preference \"" + key +
              "\" (known: show_bounding_box, show_scale_bar, color_scheme, color_map, orientation_marker_type, "
              "orientation_marker_corner)";
      return false;
    }
  }
  return true;
}

//---------------------------------------------------------------------------
int ScreenshotRunner::run(ShapeWorksStudioApp* app) {
  app_ = app;
  app_->resize(window_size_);
  app_->show();
  QTimer::singleShot(0, this, &ScreenshotRunner::start);
  return QApplication::exec();
}

//---------------------------------------------------------------------------
void ScreenshotRunner::start() {
  elapsed_.start();
  watchdog_deadline_ms = now_ms() + (timeout_seconds_ + WATCHDOG_GRACE_SECONDS) * 1000LL;

  // nothing may open a modal dialog: never ask about telemetry or look for updates
  auto& prefs = app_->prefs();
  prefs.set_telemetry_asked(true);
  prefs.set_telemetry_enabled(false);
  prefs.set_auto_update_check(false);

  // before opening the project, which applies the preferences as it loads
  QString error;
  if (!apply_preferences(&prefs, error)) {
    finish(SPEC_ERROR, error);
  }

  if (!QFileInfo(project_).isFile()) {
    finish(PROJECT_ERROR, "project file does not exist: " + project_);
  }

  try {
    app_->open_project(project_);
  } catch (std::exception& e) {
    finish(PROJECT_ERROR, "project failed to load: " + project_ + ": " + e.what());
  }
  if (!app_->session() || app_->session()->get_num_shapes() == 0) {
    finish(PROJECT_ERROR, "project failed to load or has no shapes: " + project_);
  }

  auto action = app_->findChild<QAction*>(MODE_ACTIONS[mode_]);
  if (!action) {
    finish(PROJECT_ERROR, "internal error: no action for mode " + mode_);
  }
  if (!action->isEnabled()) {
    finish(PROJECT_ERROR, "mode \"" + mode_ + "\" is not available for this project (for example, analysis needs "
                          "optimized particles)");
  }
  action->trigger();

  auto timer = new QTimer(this);
  connect(timer, &QTimer::timeout, this, &ScreenshotRunner::poll);
  timer->start(100);
}

//---------------------------------------------------------------------------
int ScreenshotRunner::count_loaded_viewers(int& total) {
  int loaded = 0;
  total = 0;
  for (auto& viewer : app_->get_visualizer()->get_lightbox()->get_viewers()) {
    if (viewer->get_shape()) {
      total++;
      if (viewer->is_ready()) {
        loaded++;
      }
    }
  }
  return loaded;
}

//---------------------------------------------------------------------------
void ScreenshotRunner::poll() {
  int total = 0;
  int loaded = count_loaded_viewers(total);

  if (elapsed_.elapsed() > timeout_seconds_ * 1000LL) {
    finish(TIMEOUT, QString("render not ready after %1 s: %2 of %3 viewers loaded%4")
                        .arg(timeout_seconds_)
                        .arg(loaded)
                        .arg(total)
                        .arg(loaded == total && total > 0 ? " (but the image never stopped changing)" : ""));
  }

  if (total == 0 || loaded < total) {
    stable_count_ = 0;
    return;
  }

  bool ready = false;
  QPixmap pixmap = app_->get_visualizer()->export_to_pixmap(size_, false, orientation_marker_, color_scale_, ready);
  if (!ready || pixmap.isNull()) {
    stable_count_ = 0;
    return;
  }

  // Loading finishes in steps (meshes, then camera, glyphs, ...): only accept an image once two
  // renders in a row are identical.
  QImage image = pixmap.toImage().convertToFormat(QImage::Format_RGB32);
  if (image == previous_) {
    stable_count_++;
  } else {
    stable_count_ = 0;
    previous_ = image;
  }
  if (stable_count_ < 1) {
    return;
  }

  if (image.size() != size_) {
    finish(WRITE_ERROR, QString("rendered %1x%2 instead of the requested %3x%4")
                            .arg(image.width())
                            .arg(image.height())
                            .arg(size_.width())
                            .arg(size_.height()));
  }
  QDir().mkpath(QFileInfo(output_file_).absolutePath());
  if (!image.save(output_file_, "PNG")) {
    finish(WRITE_ERROR, "unable to write " + output_file_);
  }
  finish(SUCCESS, QString("wrote %1 (%2x%3) in %4 s")
                      .arg(output_file_)
                      .arg(size_.width())
                      .arg(size_.height())
                      .arg(elapsed_.elapsed() / 1000.0, 0, 'f', 1));
}

//---------------------------------------------------------------------------
void ScreenshotRunner::finish(int code, const QString& message) {
  // the watchdog thread and the main thread may both get here: only the first one reports
  static std::atomic<bool> finishing{false};
  if (finishing.exchange(true)) {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  }
  if (code == SUCCESS) {
    std::fprintf(stdout, "ShapeWorksStudio screenshot: %s\n", qUtf8Printable(message));
  } else {
    std::fprintf(stderr, "ShapeWorksStudio screenshot: error: %s\n", qUtf8Printable(message));
  }
  std::fflush(stdout);
  std::fflush(stderr);
  if (settings_dir_) {
    settings_dir_->remove();
  }
  // Exit without tearing Studio down: background loaders and the Python worker can still be busy,
  // and a crash or hang on the way out must not change the result.
  // _Exit skips the exit handlers that write gcov counters, so write them here
#ifdef SW_COVERAGE
  __gcov_dump();
#endif
  std::_Exit(code);
}

}  // namespace shapeworks
