// Runs ShapeWorksStudio in screenshot mode and compares the PNG it writes with a baseline image.
//
// Modes, chosen by environment:
//   SW_STUDIO_SHOT_PINNED=1                     compare against the baseline (the pinned Linux container)
//   SW_STUDIO_SHOT_PINNED=1 SW_UPDATE_BASELINES=1 replace the baseline with the new render
//   otherwise                                   smoke test: Studio must exit 0 and write a non-blank PNG
//
// With --expect-exit <code>, the run must instead fail with that exit code and an error on stderr.
//
// Exit codes: 0 pass, 1 fail, 77 skipped (no display), which ctest reports as skipped.

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr int PASS = 0;
constexpr int FAIL = 1;
constexpr int SKIP = 77;

bool env_flag(const char* name) { return qEnvironmentVariable(name) == "1"; }

int fail(const QString& message) {
  std::fprintf(stderr, "FAIL: %s\n", qUtf8Printable(message));
  return FAIL;
}

void say(const QString& message) { std::fprintf(stdout, "%s\n", qUtf8Printable(message)); }

//! true if every pixel has the same color: a blank or black render
bool is_uniform(const QImage& image) {
  QRgb first = image.pixel(0, 0);
  for (int y = 0; y < image.height(); y++) {
    auto line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
    for (int x = 0; x < image.width(); x++) {
      if (line[x] != first) {
        return false;
      }
    }
  }
  return true;
}

struct Comparison {
  qint64 differing = 0;  // pixels where some channel differs by more than the threshold
  int max_channel_difference = 0;
  QImage diff;
};

//! Per-pixel comparison. The diff image is the baseline, dimmed, with differing pixels in red.
Comparison compare(const QImage& baseline, const QImage& output, int channel_threshold) {
  Comparison result;
  result.diff = QImage(baseline.size(), QImage::Format_RGB32);
  for (int y = 0; y < baseline.height(); y++) {
    auto g = reinterpret_cast<const QRgb*>(baseline.constScanLine(y));
    auto o = reinterpret_cast<const QRgb*>(output.constScanLine(y));
    auto d = reinterpret_cast<QRgb*>(result.diff.scanLine(y));
    for (int x = 0; x < baseline.width(); x++) {
      int diff = std::max({std::abs(qRed(g[x]) - qRed(o[x])), std::abs(qGreen(g[x]) - qGreen(o[x])),
                           std::abs(qBlue(g[x]) - qBlue(o[x]))});
      result.max_channel_difference = std::max(result.max_channel_difference, diff);
      if (diff > channel_threshold) {
        result.differing++;
        d[x] = qRgb(255, 0, 0);
      } else {
        int gray = qGray(g[x]) / 3;
        d[x] = qRgb(gray, gray, gray);
      }
    }
  }
  return result;
}

bool display_available() {
#if defined(Q_OS_LINUX)
  return !qEnvironmentVariableIsEmpty("DISPLAY") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
#else
  return true;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);

  QCommandLineParser parser;
  parser.setApplicationDescription("Studio screenshot baseline-image test");
  parser.addHelpOption();
  QCommandLineOption studio_option("studio", "ShapeWorksStudio executable.", "path");
  QCommandLineOption spec_option("spec", "Screenshot spec (JSON).", "path");
  QCommandLineOption baseline_option("baseline", "Baseline PNG.", "path");
  QCommandLineOption output_option("output", "Where Studio writes its PNG; the diff goes next to it.", "path");
  QCommandLineOption workdir_option("working-dir", "Folder that spec project paths are relative to.", "path");
  QCommandLineOption threshold_option("channel-threshold",
                                      "A pixel differs if any channel differs by more than this (0-255).", "n",
                                      "16");
  QCommandLineOption fraction_option("max-fraction", "Fail if more than this fraction of pixels differ.", "f",
                                     "0.001");
  QCommandLineOption timeout_option("timeout", "Seconds before Studio is killed.", "s", "180");
  QCommandLineOption expect_option("expect-exit", "Expect Studio to fail with this exit code.", "code");
  parser.addOptions({studio_option, spec_option, baseline_option, output_option, workdir_option, threshold_option,
                     fraction_option, timeout_option, expect_option});
  parser.process(app);

  for (const auto& required : {studio_option, spec_option, output_option}) {
    if (!parser.isSet(required)) {
      return fail("missing --" + required.names().first());
    }
  }
  bool expect_failure = parser.isSet(expect_option);
  if (!expect_failure && !parser.isSet(baseline_option)) {
    return fail("missing --baseline");
  }

  if (!display_available()) {
    say("SKIP: no display; run under xvfb-run (see Testing/StudioShotTests/README.md)");
    return SKIP;
  }

  QString output_file = QFileInfo(parser.value(output_option)).absoluteFilePath();
  QString diff_file = output_file.left(output_file.size() - QFileInfo(output_file).suffix().size() - 1) + "_diff.png";
  QDir().mkpath(QFileInfo(output_file).absolutePath());
  QFile::remove(output_file);
  QFile::remove(diff_file);

  // run Studio
  QProcess studio;
  studio.setProcessChannelMode(QProcess::SeparateChannels);
  if (parser.isSet(workdir_option)) {
    studio.setWorkingDirectory(parser.value(workdir_option));
  }
  QStringList args = {"--screenshot", QFileInfo(parser.value(spec_option)).absoluteFilePath(), "--output",
                      output_file};
  say("Running: " + parser.value(studio_option) + " " + args.join(" "));
  studio.start(parser.value(studio_option), args);
  int timeout_ms = parser.value(timeout_option).toInt() * 1000;
  bool finished = studio.waitForFinished(timeout_ms);
  if (!finished) {
    studio.kill();
    studio.waitForFinished(5000);
  }
  QString studio_stdout = QString::fromLocal8Bit(studio.readAllStandardOutput());
  QString studio_stderr = QString::fromLocal8Bit(studio.readAllStandardError());
  std::fprintf(stdout, "%s", qUtf8Printable(studio_stdout));
  std::fprintf(stdout, "%s", qUtf8Printable(studio_stderr));
  if (studio.error() == QProcess::FailedToStart) {
    return fail("could not start " + parser.value(studio_option));
  }
  if (!finished) {
    return fail(QString("Studio did not exit within %1 s and was killed").arg(timeout_ms / 1000));
  }
  int exit_code = studio.exitStatus() == QProcess::NormalExit ? studio.exitCode() : -1;

  if (expect_failure) {
    int expected = parser.value(expect_option).toInt();
    if (exit_code != expected) {
      return fail(QString("expected Studio to exit with %1, got %2").arg(expected).arg(exit_code));
    }
    if (!studio_stderr.contains("error:")) {
      return fail("expected an error message on stderr");
    }
    if (QFile::exists(output_file)) {
      return fail("Studio failed but still wrote " + output_file);
    }
    say(QString("PASS: Studio exited with %1 as expected").arg(exit_code));
    return PASS;
  }

  if (exit_code != 0) {
    return fail(exit_code < 0 ? QString("Studio crashed") : QString("Studio exited with %1").arg(exit_code));
  }

  QImage output(output_file);
  if (output.isNull()) {
    return fail("Studio exited 0 but did not write a readable PNG: " + output_file);
  }
  output = output.convertToFormat(QImage::Format_RGB32);
  if (is_uniform(output)) {
    return fail("the render is a single color (blank): " + output_file);
  }

  bool pinned = env_flag("SW_STUDIO_SHOT_PINNED");
  QString baseline_file = QFileInfo(parser.value(baseline_option)).absoluteFilePath();

  if (env_flag("SW_UPDATE_BASELINES")) {
    if (!pinned) {
      return fail(
          "SW_UPDATE_BASELINES needs SW_STUDIO_SHOT_PINNED=1: regenerate baselines only in the pinned Linux container "
          "(Testing/StudioShotTests/regenerate_baselines.sh)");
    }
    QFile::remove(baseline_file);
    if (!QFile::copy(output_file, baseline_file)) {
      return fail("unable to write baseline " + baseline_file);
    }
    say("UPDATED baseline: " + baseline_file + " -- look at it before committing");
    return PASS;
  }

  if (!pinned) {
    say("PASS (smoke test only: no baseline comparison outside the pinned environment; set SW_STUDIO_SHOT_PINNED=1 "
        "there)");
    return PASS;
  }

  QImage baseline(baseline_file);
  if (baseline.isNull()) {
    return fail("missing baseline " + baseline_file + "; create it with SW_UPDATE_BASELINES=1 in the pinned container");
  }
  baseline = baseline.convertToFormat(QImage::Format_RGB32);
  if (baseline.size() != output.size()) {
    return fail(QString("size %1x%2 does not match the baseline's %3x%4")
                    .arg(output.width())
                    .arg(output.height())
                    .arg(baseline.width())
                    .arg(baseline.height()));
  }

  int threshold = parser.value(threshold_option).toInt();
  double max_fraction = parser.value(fraction_option).toDouble();
  auto result = compare(baseline, output, threshold);
  double fraction = double(result.differing) / (double(baseline.width()) * baseline.height());
  QString stats = QString("%1 of %2 pixels differ by more than %3 (%4%, limit %5%); largest channel difference %6")
                      .arg(result.differing)
                      .arg(qint64(baseline.width()) * baseline.height())
                      .arg(threshold)
                      .arg(fraction * 100, 0, 'f', 4)
                      .arg(max_fraction * 100, 0, 'f', 4)
                      .arg(result.max_channel_difference);

  if (fraction > max_fraction) {
    result.diff.save(diff_file, "PNG");
    std::fprintf(stderr, "  baseline: %s\n  output: %s\n  diff:   %s (differing pixels in red)\n",
                 qUtf8Printable(baseline_file), qUtf8Printable(output_file), qUtf8Printable(diff_file));
    return fail(stats);
  }
  say("PASS: " + stats);
  return PASS;
}
