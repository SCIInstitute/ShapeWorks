#include <tbb/tbb.h>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QResource>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QSurfaceFormat>
#include <iostream>

#include "Profiling.h"

// itk
#include <itkMacro.h>

// vtk
#include <Applications/Configuration.h>
#include <Interface/ScreenshotRunner.h>
#include <Interface/ShapeWorksStudioApp.h>
#include <ShapeworksUtils.h>
#include <Utils/PlatformUtils.h>
#include <Logging.h>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkOpenGLRenderWindow.h>

#ifdef _WIN32
#include <Utils/WindowsCrashHandler.h>
#include <windows.h>
#endif

using namespace shapeworks;

//---------------------------------------------------------------------------
class OverrideQApplication : public QApplication {
 public:
  OverrideQApplication(int& argc, char** argv) : QApplication(argc, argv) {}

  bool event(QEvent* event) override {
    if (event->type() == QEvent::FileOpen) {
      QFileOpenEvent* openEvent = static_cast<QFileOpenEvent*>(event);
      SW_LOG("Open file {}", openEvent->file().toStdString());
      stored_filename_ = openEvent->file();
      if (file_open_callback_) {
        file_open_callback_(openEvent->file());
      }
    }

    return QApplication::event(event);
  }

  std::function<void(QString)> file_open_callback_;
  QString stored_filename_;
};

//---------------------------------------------------------------------------
static void new_log() {
  QDateTime date_time = QDateTime::currentDateTime();
  QString session_name = date_time.toString("yyyy-MM-dd_HH_mm_ss");

  auto app_data_path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QString path = app_data_path + QDir::separator() + "shapeworks" + QDir::separator() + "logs";

  QDir dir(path);
  if (!dir.exists()) {
    dir.mkpath(".");
  }

  // clean out old logs
  QStringList logs = dir.entryList(QDir::Files, QDir::Time);

  for (int i = 100; i < logs.size(); i++) {
    dir.remove(logs[i]);
  }

  QString logfile = path + QDir::separator() + "studio-" + session_name + ".txt";

  Logging::Instance().open_file_log(logfile.toStdString());
}

//---------------------------------------------------------------------------
//! VTK render windows default to 8x MSAA. Together with the FXAA that Lightbox turns on, software
//! OpenGL (Mesa llvmpipe/softpipe, as in VMs, remote X and machines without a GPU) renders every
//! viewer black. FXAA alone works there, so turn MSAA off for software renderers. Must run before any
//! VTK render window is created: the setting is read when one is constructed.
static void disable_msaa_for_software_opengl() {
  QOpenGLContext context;
  context.setFormat(QSurfaceFormat::defaultFormat());
  QOffscreenSurface surface;
  surface.setFormat(context.format());
  surface.create();
  if (!context.create() || !context.makeCurrent(&surface)) {
    SW_LOG("Unable to query the OpenGL renderer");
    return;
  }
  auto renderer = QString(reinterpret_cast<const char*>(context.functions()->glGetString(GL_RENDERER)));
  context.doneCurrent();
  SW_LOG("OpenGL renderer: {}", renderer.toStdString());

  for (const auto& software : {"llvmpipe", "softpipe", "swrast", "Software Rasterizer", "Apple Software Renderer"}) {
    if (renderer.contains(software, Qt::CaseInsensitive)) {
      SW_LOG("Software OpenGL: multisampling disabled");
      vtkOpenGLRenderWindow::SetGlobalMaximumNumberOfMultiSamples(0);
      return;
    }
  }
}

//---------------------------------------------------------------------------
int main(int argc, char** argv) {
  // tbb::task_scheduler_init init(1);

  TIME_SCOPE("ShapeWorksStudio");
  try {
    ShapeWorksUtils::initialize_path_handling();

    // screenshot mode decides scaling and settings before the QApplication exists
    bool screenshot_mode = ScreenshotRunner::requested(argc, argv);
    if (screenshot_mode) {
      ScreenshotRunner::prepare_environment();
    }

#ifdef Q_OS_MACOS
    // Prevent cursor crashes on Apple Silicon
    qputenv("QT_MAC_DISABLE_NATIVE_CURSORS", "1");
#endif

    // needed to ensure appropriate OpenGL context is created for VTK rendering.
    QSurfaceFormat format = QVTKOpenGLNativeWidget::defaultFormat();
#ifdef _WIN32
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
#endif
    format.setSamples(0);
    QSurfaceFormat::setDefaultFormat(format);

    if (!screenshot_mode) {
      QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
      QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    }

#ifdef _WIN32
    SW_LOG("ShapeWorks Studio win32 initializing...");
    init_crash_handler();
    ::SetErrorMode(0);
#endif

    new_log();
    SW_LOG("ShapeWorks Studio " SHAPEWORKS_VERSION " initializing...");

    OverrideQApplication app(argc, argv);

    std::string os_error = ShapeWorksUtils::check_minimum_os_version();
    if (!os_error.empty()) {
      SW_ERROR("{}", os_error);
      if (screenshot_mode) {
        std::cerr << os_error << "\n";
        return 1;
      }
      QMessageBox::critical(nullptr, "ShapeWorks Studio", QString::fromStdString(os_error));
      return 1;
    }
    if (PlatformUtils::is_windows() || screenshot_mode) {
      app.setStyle(QStyleFactory::create("Fusion"));
    }
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

    disable_msaa_for_software_opengl();

    std::unique_ptr<ScreenshotRunner> screenshot;
    if (screenshot_mode) {
      screenshot = ScreenshotRunner::from_command_line(app.arguments());
    }

    auto studio_app = QSharedPointer<ShapeWorksStudioApp>::create();
    QResource::registerResource(RSCS_FILE);
    studio_app->setWindowIcon(QIcon(ICON_FILE));
    studio_app->initialize_vtk();

    if (screenshot) {
      return screenshot->run(studio_app.data());
    }

    studio_app->show();

    bool project_loaded = false;
    app.file_open_callback_ = [&](QString filename) {
      studio_app->hide_splash_screen();
      studio_app->open_project(filename);
      project_loaded = true;
    };

    // Try to process a QEvent::FileOpen event before showing the splash screen
    QApplication::processEvents();
    QApplication::processEvents();

    if (argc > 1) {
      QString filename = QString(argv[1]);
      if (filename.endsWith(".xlsx", Qt::CaseInsensitive) || filename.endsWith(".xml", Qt::CaseInsensitive) ||
          filename.endsWith(".swproj", Qt::CaseInsensitive)) {
        QTimer::singleShot(0, [=]() { studio_app->open_project(filename); });
      } else {
        QStringList files;
        QDir dir(".");
        for (int i = 1; i < argc; i++) {
          // need to rewrite as the project path will be set to the first file
          files << dir.absoluteFilePath(argv[i]);
        }
        QTimer::singleShot(0, [=]() { studio_app->import_files(files); });
      }
    } else {
      if (!project_loaded) {
        studio_app->show_splash_screen();
      }
    }

    if (!project_loaded && !app.stored_filename_.isEmpty()) {
      app.file_open_callback_(app.stored_filename_);
    }

    auto rc = app.exec();
    TIME_FINALIZE();
    return rc;
  } catch (itk::ExceptionObject& excep) {
    std::cerr << excep << std::endl;
  } catch (std::exception& e) {
    std::cerr << "Exception caught!" << std::endl;
    std::cerr << e.what() << "\n";
  }
  return 1;
}
