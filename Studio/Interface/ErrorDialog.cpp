#include "ErrorDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace shapeworks {

namespace {
// a message longer than this goes in the scrollable details rather than the headline
constexpr int MAX_HEADLINE_LENGTH = 160;
// a label can't wrap a long word (e.g. a path), and would widen the dialog to fit it
constexpr int MAX_HEADLINE_WORD_LENGTH = 50;

//---------------------------------------------------------------------------
QString move_source_location(const QString& message) {
  // At the debug log level, errors begin with "[file.cpp|line] Error: ", which is noise in a headline
  static const QRegularExpression header(R"(^\[([^\]|]+)\|(\d+)\]\s*(Error:\s*)?)");
  auto match = header.match(message);
  if (!match.hasMatch()) {
    return message;
  }
  return message.mid(match.capturedLength()) + QString("\n\n(%1, line %2)").arg(match.captured(1), match.captured(2));
}

//---------------------------------------------------------------------------
bool fits_headline(const QString& text) {
  if (text.length() > MAX_HEADLINE_LENGTH) {
    return false;
  }
  const auto words = text.split(QRegularExpression("\\s+"));
  return std::all_of(words.begin(), words.end(),
                     [](const QString& word) { return word.length() <= MAX_HEADLINE_WORD_LENGTH; });
}
}  // namespace

//---------------------------------------------------------------------------
ErrorDialog::ErrorDialog(QWidget* parent) : QDialog(parent) {
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
#ifdef Q_OS_MACOS
  // Unlike on other platforms, a dialog doesn't stay above its parent on macOS, but a tool window does
  setWindowFlags(windowFlags() | Qt::Tool);
#endif

  icon_label_ = new QLabel(this);

  headline_label_ = new QLabel(this);
  headline_label_->setTextFormat(Qt::PlainText);
  headline_label_->setWordWrap(true);
  headline_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  auto headline_font = headline_label_->font();
  headline_font.setBold(true);
  headline_label_->setFont(headline_font);

  details_ = new QPlainTextEdit(this);
  details_->setReadOnly(true);
  details_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

  suppress_checkbox_ = new QCheckBox(this);

  auto* copy_button = new QPushButton(tr("Copy"), this);
  auto* log_button = new QPushButton(tr("Show Log"), this);
  auto* ok_button = new QPushButton(tr("OK"), this);
  // No default button: macOS draws a default button in a tool window that isn't focused with white
  // text on a white background.  Return is handled in keyPressEvent instead.  (A QDialogButtonBox
  // would make OK the default again whenever the dialog is shown.)
  for (auto* button : {copy_button, log_button, ok_button}) {
    button->setAutoDefault(false);
  }
  connect(copy_button, &QPushButton::clicked, this, &ErrorDialog::copy_messages);
  connect(log_button, &QPushButton::clicked, this, &ErrorDialog::show_log);
  connect(ok_button, &QPushButton::clicked, this, &QDialog::accept);

  auto* button_layout = new QHBoxLayout;
  button_layout->addWidget(copy_button);
  button_layout->addWidget(log_button);
  button_layout->addStretch();
  button_layout->addWidget(ok_button);

  auto* header_layout = new QHBoxLayout;
  header_layout->addWidget(icon_label_, 0, Qt::AlignTop);
  header_layout->addWidget(headline_label_, 1);

  auto* layout = new QVBoxLayout(this);
  layout->addLayout(header_layout);
  layout->addWidget(details_, 1);
  layout->addWidget(suppress_checkbox_);
  layout->addLayout(button_layout);

  setMinimumWidth(480);
}

//---------------------------------------------------------------------------
void ErrorDialog::show_error(const QString& message) { add_message(errors_, move_source_location(message.trimmed())); }

//---------------------------------------------------------------------------
void ErrorDialog::show_warning(const QString& message) {
  if (suppressed_warnings_.contains(message.trimmed())) {
    return;
  }
  add_message(warnings_, message.trimmed());
}

//---------------------------------------------------------------------------
void ErrorDialog::done(int result) {
  if (suppress_checkbox_->isChecked()) {
    for (const auto& warning : warnings_) {
      suppressed_warnings_.insert(warning);
    }
  }
  messages_.clear();
  errors_.clear();
  warnings_.clear();
  QDialog::done(result);
}

//---------------------------------------------------------------------------
void ErrorDialog::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
    accept();
    return;
  }
  QDialog::keyPressEvent(event);
}

//---------------------------------------------------------------------------
void ErrorDialog::copy_messages() { QApplication::clipboard()->setText(get_full_text()); }

//---------------------------------------------------------------------------
void ErrorDialog::add_message(QStringList& list, const QString& message) {
  // a repeat of something already on display adds nothing
  if (message.isEmpty() || list.contains(message)) {
    return;
  }
  list << message;
  messages_ << message;
  update_display();

  if (!isVisible()) {
    adjustSize();
    show();
  }
}

//---------------------------------------------------------------------------
void ErrorDialog::update_display() {
  const bool has_errors = !errors_.isEmpty();
  setWindowTitle(has_errors ? tr("Error") : tr("Warning"));

  const auto pixmap = has_errors ? QStyle::SP_MessageBoxCritical : QStyle::SP_MessageBoxWarning;
  const int icon_size = style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, this);
  icon_label_->setPixmap(style()->standardIcon(pixmap, nullptr, this).pixmap(icon_size, icon_size));

  const auto headline = get_headline();
  headline_label_->setText(headline);

  if (messages_.size() > 2) {
    // append, so that the scroll position and selection are left alone
    details_->appendPlainText("\n" + messages_.last());
  } else {
    auto text = get_full_text();
    if (messages_.size() == 1 && text.startsWith(headline)) {
      // the headline is the first line of the message, don't repeat it (with more than one message,
      // the headline is a count instead)
      text = text.mid(headline.length()).trimmed();
    }
    details_->setPlainText(text);
  }

  const bool show_details = !details_->document()->isEmpty();
  if (show_details && details_->isHidden() && isVisible()) {
    resize(width(), height() + details_->sizeHint().height());
  }
  details_->setVisible(show_details);

  // The choice only covers the warnings that were on display when it was made, so a new message
  // resets it.  Errors can't be suppressed.
  suppress_checkbox_->setChecked(false);
  suppress_checkbox_->setVisible(!has_errors);
  suppress_checkbox_->setText(warnings_.size() > 1 ? tr("Don't show these warnings again")
                                                   : tr("Don't show this warning again"));
}

//---------------------------------------------------------------------------
QString ErrorDialog::get_headline() const {
  if (messages_.size() == 1) {
    const auto first_line = messages_.first().section('\n', 0, 0).trimmed();
    if (fits_headline(first_line)) {
      return first_line;
    }
    return errors_.isEmpty() ? tr("ShapeWorks reported a warning") : tr("An error occurred");
  }

  QStringList counts;
  if (!errors_.isEmpty()) {
    counts << (errors_.size() == 1 ? tr("1 error") : tr("%1 errors").arg(errors_.size()));
  }
  if (!warnings_.isEmpty()) {
    counts << (warnings_.size() == 1 ? tr("1 warning") : tr("%1 warnings").arg(warnings_.size()));
  }
  return counts.join(tr(" and "));
}

//---------------------------------------------------------------------------
QString ErrorDialog::get_full_text() const { return messages_.join("\n\n"); }

}  // namespace shapeworks
