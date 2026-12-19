#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QSize>
#include <QString>
#include <QTemporaryDir>
#include <memory>

class Preferences;

namespace shapeworks {

class ShapeWorksStudioApp;

//! Headless screenshot mode: ShapeWorksStudio --screenshot <spec.json> --output <out.png>
/*!
 * Reads a JSON spec, opens its project, switches to the requested mode, applies view settings,
 * waits until every viewer's shape is loaded, writes the render to a PNG, and exits.
 * Every failure (bad spec, project that won't load, render never ready, unwritable output)
 * prints a message on stderr and exits non-zero; a watchdog guarantees it never hangs.
 *
 * Spec keys (only "project" is required):
 *   "name"               free text, ignored
 *   "description"        free text, ignored
 *   "project"            project file, relative to the working directory
 *   "mode"               data | groom | optimize | analysis   (default: data)
 *   "preferences"        {"show_bounding_box": bool, "show_scale_bar": bool, "color_scheme": int,
 *                         "color_map": int, "orientation_marker_type": "medical"|"triad"|"none",
 *                         "orientation_marker_corner": "upper_right"|"lower_right"|"lower_left"|"upper_left"}
 *   "orientation_marker" bool, passed to Visualizer::export_to_pixmap (default false)
 *   "color_scale"        bool, passed to Visualizer::export_to_pixmap (default false)
 *   "size"               [width, height] of the PNG (default [800, 600])
 *   "window_size"        [width, height] of the main window (default [1280, 960])
 *   "timeout"            seconds to wait for the render (default 60)
 *
 * Unknown keys are errors, so a typo fails instead of silently producing a different image.
 */
class ScreenshotRunner : public QObject {
  Q_OBJECT
 public:
  //! Exit codes
  enum ExitCode { SUCCESS = 0, USAGE_ERROR = 2, SPEC_ERROR = 3, PROJECT_ERROR = 4, TIMEOUT = 5, WRITE_ERROR = 6 };

  //! True if the raw command line asks for screenshot mode (checked before QApplication exists)
  static bool requested(int argc, char** argv);

  //! Settings that must be made before the QApplication is created: no high-DPI scaling, throwaway
  //! QSettings (the user's preferences neither affect the image nor get changed), and a watchdog.
  static void prepare_environment();

  //! Parse --screenshot/--output and load the spec. Exits with a message on any problem.
  static std::unique_ptr<ScreenshotRunner> from_command_line(const QStringList& arguments);

  ScreenshotRunner(QString spec_file, QString output_file);

  //! Show the window, run the event loop and take the screenshot. Never returns normally.
  int run(ShapeWorksStudioApp* app);

 private:
  void load_spec();
  void start();
  void poll();
  //! Apply the spec's preferences to prefs, or only validate them when prefs is null
  bool apply_preferences(Preferences* prefs, QString& error);
  int count_loaded_viewers(int& total);

  //! Print the message (stdout on success, stderr otherwise) and exit the process with code
  [[noreturn]] static void finish(int code, const QString& message);

  ShapeWorksStudioApp* app_ = nullptr;
  QString spec_file_;
  QString output_file_;

  QString project_;
  QString mode_ = "data";
  QJsonObject preferences_;
  bool orientation_marker_ = false;
  bool color_scale_ = false;
  QSize size_{800, 600};
  QSize window_size_{1280, 960};
  int timeout_seconds_ = 60;

  QElapsedTimer elapsed_;
  QImage previous_;
  int stable_count_ = 0;

  static std::unique_ptr<QTemporaryDir> settings_dir_;
};

}  // namespace shapeworks
