#pragma once

#include <QDialog>

#include "Data/Preferences.h"

class Ui_PreferencesWindow;
class QAbstractButton;

namespace shapeworks {



//! Qt UI dialog to control preferences
/*!
 * The PreferenceWindow provides controls over preferences for the
 * application.  It is synchronized with the singleton Preference object
 */
class PreferencesWindow : public QDialog {
  Q_OBJECT

 public:
  PreferencesWindow(QWidget* parent, Preferences& prefs);

  void set_values_from_preferences();

  void closeEvent(QCloseEvent* event) override;

 public Q_SLOTS:
  void on_mesh_cache_enabled_stateChanged(int state);
  void on_mesh_cache_memory_valueChanged(int value);
  void on_memory_limit_valueChanged(int value);
  void on_color_scheme_currentIndexChanged(int index);
  void on_pca_range_valueChanged(double value);
  void on_pca_steps_valueChanged(int value);
  void on_parallel_enabled_toggled(bool b);
  void on_num_threads_valueChanged(int i);

  void accept() override;

  void restore_defaults();

  void save_to_preferences();

 Q_SIGNALS:
  void clear_cache();
  void update_view();
  void slider_update();

 private:
  void update_labels();

  //! Text for the memory limit and mesh cache values, e.g. "19.2 GB of 96.0 GB (20%)"
  static QString memory_limit_text(int limit_percent);
  static QString mesh_cache_text(int limit_percent, int cache_percent);
  Preferences& preferences_;
  Ui_PreferencesWindow* ui_;
};

}
