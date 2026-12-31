// Reklámblokkok a playlistben: alul- vagy túltöltés és késés jelzése a blokk fejlécén.
#include "ui/MainWindow.h"

#include "db/Database.h"
#include "i18n.h"
#include "ui/Theme.h"

#include <algorithm>

namespace {

constexpr qint64 kLateMs = 3 * 60 * 1000;      // ennyivel a tervezett kezdés után már „késik” (a zene közé illesztés ingadozása alatt)

QString mmss(qint64 ms)
{
    const qint64 s = (std::llabs(ms) + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

// A reklámblokkok tartalmi hossza és tervezett kezdése (a teljes újrarajzoláskor; a késés a becsült kezdésekből jön).
void MainWindow::updateBlockChecks()
{
    blockChecks_.clear();
    QVector<int> ids;
    for (const Row &r : std::as_const(rows_))
        if (r.groupId) ids << r.id;
    if (ids.isEmpty()) return;
    const QHash<int, int> ads = db_->adEntryGroups(ids);      // sor → blokkcsoport
    if (ads.isEmpty()) return;
    const QHash<int, qint64> due = db_->adEntryDue(ids);
    const QVector<AdGroup> groups = db_->adGroups();
    for (const Row &r : std::as_const(rows_)) {
        if (!r.groupId || !ads.contains(r.id)) continue;
        BlockCheck &c = blockChecks_[r.groupId];
        c.adGroup = ads.value(r.id);
        if (const qint64 d = due.value(r.id, 0); d > 0 && (!c.due || d < c.due)) c.due = d;
    }
    for (auto it = blockChecks_.begin(); it != blockChecks_.end(); ++it) {
        BlockCheck &c = it.value();
        const AdGroup *g = &groups.first();
        for (const AdGroup &x : groups)
            if (x.id == c.adGroup) g = &x;
        for (const Row &r : std::as_const(rows_)) {
            if (r.groupId != it.key() || r.parked || r.overlay || r.state == Row::Skipped || r.state == Row::Failed) continue;
            if (r.item.id == g->introItem || r.item.id == g->outroItem) continue;
            c.lengthMs += r.item.airMs();
        }
        qint64 diff = 0;
        c.state = g->check(c.lengthMs, &diff);
        c.diffMs = diff;
        c.goalMs = qint64(c.state > 0 || g->targetS <= 0 ? g->maxBlockS : g->targetS) * 1000;
    }
}

MainWindow::BlockBadge MainWindow::blockBadge(int first, int count) const
{
    BlockBadge out;
    if (first < 0 || first >= rows_.size()) return out;
    const auto it = blockChecks_.constFind(rows_[first].groupId);
    if (it == blockChecks_.cend()) return out;
    const Row *next = nullptr;
    bool started = false;
    for (int i = first; i < first + count && i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (r.state == Row::Playing || r.state == Row::Played) started = true;
        if (!next && r.live()) next = &r;
    }
    if (!next) return out;                          // már lement: nincs mit jelezni
    out.length = mmss(it->lengthMs) + QStringLiteral(" / ") + mmss(it->goalMs);
    const QDateTime expected = plannedStart_.value(next->id);
    const qint64 late = !started && it->due > 0 && expected.isValid() ? expected.toMSecsSinceEpoch() - it->due * 1000 : 0;
    if (late > kLateMs) {
        out.text = TR("késik +%1").arg(mmss(late));
        out.expected = TR("várható kezdés %1").arg(expected.toString(QStringLiteral("HH:mm:ss")));
        out.back = QColor(QStringLiteral("#3d1a14"));
        out.fore = QColor(QStringLiteral("#ffb3a5"));
    } else if (it->state > 0) {
        out.text = TR("túltöltött +%1").arg(mmss(it->diffMs));
        out.back = QColor(QStringLiteral("#3d1a14"));
        out.fore = QColor(QStringLiteral("#ffb3a5"));
    } else if (it->state < 0) {
        out.text = TR("alultöltött −%1").arg(mmss(it->diffMs));
        out.back = QColor(QStringLiteral("#4a3a12"));
        out.fore = QColor(QStringLiteral("#ffd98a"));
    } else {
        out.text = TR("rendben");
        out.back = QColor(QStringLiteral("#173826"));
        out.fore = QColor(QStringLiteral("#9ff0c0"));
    }
    return out;
}
