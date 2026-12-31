// Beállítások → Műsorvezetői nézet: mi látsszon, a gyorsgombok fala, a szövegméret, indítás és zárolás (PIN-kód).
#include "CartwallPanel.h"
#include "ui/SettingsDialog.h"

#include "db/Database.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/PresenterView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

void SettingsDialog::addPresenterPage(QVBoxLayout *root, Database *db)
{
    auto caption = [root](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("caption");
        root->addWidget(l);
    };
    auto note = [root](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        root->addWidget(l);
    };
    note(TR("Egyetlen, nagy betűs képernyő annak, aki csak műsort vezet: mi szól és mennyi van hátra, mi jön, a következő fix "
            "pont, a mikrofon, a jegyzetek és néhány gyorsgomb. Bekapcsolás: F11, az Ablakok menü, vagy a menüsor jobb oldalán a "
            "„Műsorvezetői nézet” gomb. A lejátszás közben ugyanúgy megy tovább. A beállítások gépenként tárolódnak."));
    auto *open = new QPushButton(TR("Műsorvezetői nézet megnyitása"));
    auto *or_ = new QHBoxLayout;
    or_->addWidget(open);
    or_->addStretch(1);
    root->addLayout(or_);
    connect(open, &QPushButton::clicked, this, [this] {
        close();
        main_->setPresenterMode(true);
    });

    caption(TR("MI LÁTSZIK"));
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(24);
    const struct { const char *key, *label; } items[] = {
        {"showNext", QT_TRANSLATE_NOOP("", "Következő elem és indítógomb")},
        {"showUpcoming", QT_TRANSLATE_NOOP("", "Utána jövő elemek (4 sor)")},
        {"showFixed", QT_TRANSLATE_NOOP("", "Következő fix pont visszaszámlálása")},
        {"showMic", QT_TRANSLATE_NOOP("", "Mikrofon gomb")},
        {"showNotes", QT_TRANSLATE_NOOP("", "Jegyzetek")},
        {"showCarts", QT_TRANSLATE_NOOP("", "Gyorsgombok a cartwallból")},
        {"showMode", QT_TRANSLATE_NOOP("", "Üzemmód (Manuális / Live Assist / Automata)")},
    };
    int n = 0;
    for (const auto &it : items) {
        const QString key = QStringLiteral("presenter/") + QLatin1String(it.key);
        auto *cb = new QCheckBox(TR(it.label));
        cb->setObjectName(QLatin1String(it.key));
        cb->setChecked(QSettings().value(key, true).toBool());
        grid->addWidget(cb, n / 2, n % 2);
        ++n;
        connect(cb, &QCheckBox::toggled, this, [this, key](bool on) {
            QSettings().setValue(key, on);
            main_->reloadPresenterSettings();
        });
    }
    root->addLayout(grid);
    note(TR("A most szóló elem és a hátralévő idő mindig látszik."));

    auto *form = new QFormLayout;
    auto *wall = new QComboBox;
    wall->setObjectName("presenterWall");
    wall->addItem(TR("A cartwallon épp kiválasztott fal"), 0);
    for (const Cartwall &w : CartwallPanel::visibleWalls(db)) wall->addItem(w.name, w.id);
    wall->setCurrentIndex(std::max(0, wall->findData(QSettings().value(QStringLiteral("presenter/cartWall"), 0).toInt())));
    auto *scale = new QComboBox;
    scale->setObjectName("presenterScale");
    scale->addItem(TR("Normál"), 0.85);
    scale->addItem(TR("Nagy (alap)"), 1.0);
    scale->addItem(TR("Nagyon nagy"), 1.2);
    {
        const double cur = QSettings().value(QStringLiteral("presenter/scale"), 1.0).toDouble();
        int best = 1;
        for (int i = 0; i < scale->count(); ++i)
            if (std::abs(scale->itemData(i).toDouble() - cur) < 0.01) best = i;
        scale->setCurrentIndex(best);
    }
    form->addRow(TR("Gyorsgombok fala"), wall);
    form->addRow(TR("Szövegméret"), scale);
    root->addLayout(form);
    note(TR("A gyorsgombok a fal első hat gombja."));
    connect(wall, &QComboBox::activated, this, [this, wall] {
        QSettings().setValue(QStringLiteral("presenter/cartWall"), wall->currentData().toInt());
        main_->reloadPresenterSettings();
    });
    connect(scale, &QComboBox::activated, this, [this, scale] {
        QSettings().setValue(QStringLiteral("presenter/scale"), scale->currentData().toDouble());
        main_->reloadPresenterSettings();
    });

    caption(TR("INDÍTÁS ÉS ZÁROLÁS"));
    auto *atStart = new QCheckBox(TR("Indításkor a műsorvezetői nézet nyíljon meg"));
    atStart->setObjectName("presenterAtStart");
    atStart->setChecked(QSettings().value(QStringLiteral("presenter/atStart"), false).toBool());
    root->addWidget(atStart);
    connect(atStart, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("presenter/atStart"), on); });
    auto *lock = new QCheckBox(TR("Zárolt mód: a teljes nézethez PIN-kód kell"));
    lock->setObjectName("presenterLocked");
    lock->setChecked(QSettings().value(QStringLiteral("presenter/locked"), false).toBool());
    auto *pinBtn = new QPushButton(PresenterView::hasPin() ? TR("PIN-kód módosítása…") : TR("PIN-kód megadása…"));
    auto *lr = new QHBoxLayout;
    lr->addWidget(lock);
    lr->addSpacing(16);
    lr->addWidget(pinBtn);
    lr->addStretch(1);
    root->addLayout(lr);
    note(TR("Zárolt módban a műsorvezető nem éri el a beállításokat, a playlist szerkesztését és a hangtárat, és a gyorsbillentyűk "
            "sem működnek (a mikrofon és a jobb Ctrl igen). A teljes nézet: „Teljes nézet” gomb, F11 vagy Ctrl+Shift+F12, "
            "mindegyik a PIN-kódot kéri."));
    auto askPin = [this, pinBtn]() -> bool {
        bool ok = false;
        const QString a = QInputDialog::getText(this, TR("PIN-kód"), TR("Új PIN-kód (legalább 4 számjegy):"), QLineEdit::Password,
                                                QString(), &ok);
        if (!ok) return false;
        if (a.size() < 4) {
            QMessageBox::warning(this, TR("PIN-kód"), TR("A PIN-kód legalább 4 karakter legyen."));
            return false;
        }
        const QString b = QInputDialog::getText(this, TR("PIN-kód"), TR("Még egyszer:"), QLineEdit::Password, QString(), &ok);
        if (!ok) return false;
        if (a != b) {
            QMessageBox::warning(this, TR("PIN-kód"), TR("A két PIN-kód nem egyezik."));
            return false;
        }
        PresenterView::setPin(a);
        pinBtn->setText(TR("PIN-kód módosítása…"));
        return true;
    };
    connect(pinBtn, &QPushButton::clicked, this, [askPin] { askPin(); });
    connect(lock, &QCheckBox::toggled, this, [this, lock, askPin](bool on) {
        if (on && !PresenterView::hasPin() && !askPin()) {
            lock->blockSignals(true);
            lock->setChecked(false);
            lock->blockSignals(false);
            return;
        }
        QSettings().setValue(QStringLiteral("presenter/locked"), on);
        main_->reloadPresenterSettings();
    });
    root->addStretch(1);
}
