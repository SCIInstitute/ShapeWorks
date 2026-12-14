#pragma once

#include <QDialog>
#include <QSet>
#include <QStringList>

class QCheckBox;
class QLabel;
class QPlainTextEdit;

namespace shapeworks {

//! Error and warning dialog
/*!
 * Shows errors and warnings as plain text.  Messages that arrive while the dialog is open are added
 * to it, rather than each opening another dialog.
 */
class ErrorDialog : public QDialog {
  Q_OBJECT

 public:
  explicit ErrorDialog(QWidget* parent = nullptr);

  //! show an error, errors are always shown
  void show_error(const QString& message);

  //! show a warning, unless the user has asked not to see this one again
  void show_warning(const QString& message);

  //! apply the "don't show again" choice and forget the messages that were shown
  void done(int result) override;

 protected:
  void keyPressEvent(QKeyEvent* event) override;

 Q_SIGNALS:

  //! the user asked to see the message log
  void show_log();

 private Q_SLOTS:

  //! put all of the messages on the clipboard
  void copy_messages();

 private:
  void add_message(QStringList& list, const QString& message);

  void update_display();

  //! one line description of everything being shown
  QString get_headline() const;

  //! every message, in order of arrival
  QString get_full_text() const;

  QLabel* icon_label_;
  QLabel* headline_label_;
  QPlainTextEdit* details_;
  QCheckBox* suppress_checkbox_;

  // everything currently displayed, in order of arrival, and the same split by type
  QStringList messages_;
  QStringList errors_;
  QStringList warnings_;

  // warnings not to show again, until Studio is restarted
  QSet<QString> suppressed_warnings_;
};

}  // namespace shapeworks
