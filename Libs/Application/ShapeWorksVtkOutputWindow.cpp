#include "ShapeWorksVtkOutputWindow.h"

#include <Logging.h>
#include <MemoryMonitor.h>
#include <vtkObjectFactory.h>

namespace shapeworks {

vtkStandardNewMacro(ShapeWorksVtkOutputWindow);

//---------------------------------------------------------------------------
ShapeWorksVtkOutputWindow::ShapeWorksVtkOutputWindow() {}

//---------------------------------------------------------------------------
void ShapeWorksVtkOutputWindow::DisplayErrorText(const char* text) {
  // VTK logs a failed allocation and carries on, usually into a crash; remember it so the crash can be reported
  // as running out of memory
  if (text && MemoryMonitor::is_allocation_failure_message(text)) {
    MemoryMonitor::note_allocation_failure();
  }
  SW_ERROR(text);
}

//---------------------------------------------------------------------------
void ShapeWorksVtkOutputWindow::DisplayWarningText(const char* text) { SW_WARN(text); }

//---------------------------------------------------------------------------
void ShapeWorksVtkOutputWindow::DisplayGenericWarningText(const char* text) { SW_WARN(text); }

//---------------------------------------------------------------------------
void ShapeWorksVtkOutputWindow::DisplayDebugText(const char* text) { SW_DEBUG(text); }

//---------------------------------------------------------------------------

}  // namespace shapeworks
