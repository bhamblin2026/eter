#include "NotesPanel.h"

#include "db/Database.h"
#include "i18n.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

NotesPanel::NotesPanel(Database *db, QWidget *parent) : QWidget(parent), db_(db)
{
    setObjectName("notesPanel");
    setMinimumSize(220, 160);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(10, 6, 10, 6);
    h->setSpacing(8);
    status_ = new QLabel;
    status_->setObjectName("small");
    h->addWidget(status_, 1);
    auto *stamp = new QPushButton(TR("Időbélyeg"));
    stamp->setObjectName("notesStamp");
    stamp->setToolTip(TR("A mostani dátum és idő beszúrása a kurzorhoz (új bejegyzés kezdetéhez)"));
    stamp->setFocusPolicy(Qt::NoFocus);
    h->addWidget(stamp);
    root->addWidget(head);

    edit_ = new QPlainTextEdit;
    edit_->setObjectName("notesEdit");
    edit_->setFrameShape(QFrame::NoFrame);
    edit_->setPlaceholderText(TR("Jegyzetek: teendők, hirdetések, telefonszámok, az adás menete… Gépelés közben magától menti."));
    edit_->setTabChangesFocus(true);
    root->addWidget(edit_, 1);

    saveTimer_ = new QTimer(this);
    saveTimer_->setSingleShot(true);
    saveTimer_->setInterval(800);
    connect(saveTimer_, &QTimer::timeout, this, &NotesPanel::save);
    connect(edit_, &QPlainTextEdit::textChanged, this, [this] {
        if (loading_) return;
        status_->setText(TR("Mentés…"));
        saveTimer_->start();
    });
    connect(stamp, &QPushButton::clicked, this, [this] {
        QTextCursor c = edit_->textCursor();
        if (c.positionInBlock() > 0) c.insertText(QStringLiteral("\n"));
        c.insertText(QLocale().toString(eter::wallNow(), QStringLiteral("yyyy.MM.dd. HH:mm")) + QStringLiteral(" – "));
        edit_->setTextCursor(c);
        edit_->setFocus();
    });
    load();
}

NotesPanel::~NotesPanel()
{
    if (saveTimer_->isActive()) save();
}

void NotesPanel::load()
{
    const QString text = db_->setting("notes_text");
    if (text == edit_->toPlainText()) return;
    loading_ = true;
    edit_->setPlainText(text);
    loading_ = false;
    const QString at = db_->setting("notes_saved_at");
    status_->setText(at.isEmpty() ? QString() : TR("Mentve: %1").arg(at));
}

void NotesPanel::save()
{
    const QString at = QLocale().toString(eter::wallNow(), QStringLiteral("yyyy.MM.dd. HH:mm"));
    db_->setSetting("notes_text", edit_->toPlainText());
    db_->setSetting("notes_saved_at", at);
    status_->setText(TR("Mentve: %1").arg(at));
}

// Megjelenéskor (például egy másik gép módosította az SQL szerveren) frissít, ha épp nem gépelnek benne.
void NotesPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (!saveTimer_->isActive() && !edit_->hasFocus()) load();
}
