// Testreszabható gyorsbillentyűk a főablakban (a lista és a tárolás: Shortcuts.cpp; a beállító oldal:
// SettingsShortcuts.cpp).
#include "ui/MainWindow.h"
#include "ui/Shortcuts.h"

#include "i18n.h"
#include "ui/PlaylistTable.h"

#include <QAction>

void MainWindow::bindShortcut(const QString &id, QAction *a)
{
    if (!a) return;
    scActions_.insert(id, a);
    // A főablakhoz is: a rejtett menüsor (letisztult nézet) menüpontjainak billentyűi így is működnek.
    if (!actions().contains(a)) addAction(a);
    applyShortcuts();
}

// A menüpont nélküli műveletek (lejátszók, kiúsztatás, cartwall): a főablak (és kiemelt paneljei) gyorsbillentyűi.
// Szövegmezőben a módosító nélküli billentyűk (például a cartwall számai) a gépelésé maradnak.
void MainWindow::setupControlShortcuts()
{
    QStringList ids{QStringLiteral("play_a"), QStringLiteral("play_b"), QStringLiteral("play_c"),
                    QStringLiteral("fade_a"), QStringLiteral("fade_b"), QStringLiteral("fade_c"), QStringLiteral("cart_stop"),
                    QStringLiteral("view_library"), QStringLiteral("view_cart"), QStringLiteral("view_played"),
                    QStringLiteral("focus_search"), QStringLiteral("focus_playlist"),
                    QStringLiteral("focus_next_pane"), QStringLiteral("focus_prev_pane"), QStringLiteral("item_edit_2")};
    for (int i = 1; i <= 16; ++i) ids << QStringLiteral("cart_%1").arg(i);
    for (const QString &id : ids) {
        auto *a = new QAction(Shortcuts::def(id).label, this);
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, [this, id] { runControl(id); });
        addAction(a);
        bindShortcut(id, a);
    }
}

void MainWindow::applyShortcuts()
{
    Shortcuts &sc = Shortcuts::instance();
    for (auto it = scActions_.cbegin(); it != scActions_.cend(); ++it) {
        QAction *a = it.value();
        if (!a) continue;
        QString key = sc.key(it.key());
        // Az F2 0.158.0-tól az elem szerkesztéséé is: ha valaki korábban másra állította, az marad érvényben.
        if (it.key() == QLatin1String("item_edit_2") && sc.isDefault(it.key()) && !sc.conflict(it.key(), key).isEmpty()) key.clear();
        const QString base = a->text().section(QLatin1Char('\t'), 0, 0);   // a felirat (egy korábbi „\tJobb Ctrl” nélkül)
        if (Shortcuts::isSolo(key)) {
            // Egyedülálló módosító (jobb Ctrl…): az eventFilter kezeli, a menüben a felirat mutatja.
            a->setShortcut({});
            a->setText(base + QStringLiteral("\t") + Shortcuts::display(key));
        } else {
            QList<QKeySequence> keys;
            if (!key.isEmpty()) keys << QKeySequence::fromString(key, QKeySequence::PortableText);
            // Az Újra alapból Ctrl+Y-ra is (mint eddig).
            if (it.key() == QLatin1String("redo") && key == QLatin1String("Ctrl+Shift+Z")) keys << QKeySequence(Qt::CTRL | Qt::Key_Y);
            a->setShortcuts(keys);
            if (a->text() != base) a->setText(base);   // csak a korábbi „\t…” jelzés kerül le
        }
    }
    if (table_) table_->setKeys(sc.key(QStringLiteral("delete")), sc.key(QStringLiteral("home")));
    reloadMicSettings();
}
