// Az órapanel „Elem” és „Blokk” sora: mi szól, meddig, és hol tart a blokk (vagy a következő fix pontig tartó szakasz).
#include "ui/MainWindow.h"

#include "core/StationTime.h"
#include "audio/Source.h"
#include "i18n.h"
#include "ui/AirProgress.h"
#include "ui/PlayerWidget.h"

#include <algorithm>

namespace {

QString airLeftText(qint64 ms)
{
    const qint64 s = (std::max<qint64>(0, ms) + 999) / 1000;
    if (s >= 3600) return QStringLiteral("−%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("−%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

void MainWindow::updateAirProgress()
{
    if (!airProgress_ || airProgress_->isHidden()) return;
    AirProgress::Line item, block;
    const QDateTime now = eter::now();
    const int p = onAirPlayer();
    const Row *cur = nullptr;
    qint64 pos = 0, len = 0;
    if (p >= 0) {
        cur = rowById(players_[p]->rowId);
        pos = players_[p]->position() * 1000 / eter::kRate;
        len = players_[p]->playEnd() * 1000 / eter::kRate;
    }
    if (cur && len > 0) {
        const Item &it = cur->item;
        item.title = it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title;
        item.left = airLeftText(len - pos);
        item.segments = {{1, std::clamp(double(pos) / len, 0.0, 1.0)}};
        item.ad = it.kind == QLatin1String("ad");
    }

    if (cur && cur->groupId > 0 && len > 0) {
        // A blokk: az egymás mellett álló, azonos csoportú sorok.
        const int at = indexOfRow(cur->id);
        int from = at, to = at;
        while (from > 0 && rows_[from - 1].groupId == cur->groupId) --from;
        while (to + 1 < rows_.size() && rows_[to + 1].groupId == cur->groupId) ++to;
        int n = 0, k = 0;
        qint64 left = std::max<qint64>(0, len - pos);
        for (int i = from; i <= to; ++i) {
            const Row &r = rows_[i];
            if (r.parked || r.overlay || r.state == Row::Skipped || r.state == Row::Failed) continue;
            ++n;
            if (r.item.kind == QLatin1String("ad")) block.ad = true;
            if (r.id == cur->id) {
                k = n;
                block.segments.push_back({double(len), std::clamp(double(pos) / len, 0.0, 1.0)});
            } else if (i < at) {
                block.segments.push_back({double(r.playedMs >= 0 ? r.playedMs : rowAirMs(r)), 1});
            } else {
                const qint64 ms = rowAirMs(r);
                block.segments.push_back({double(ms), 0});
                if (r.state != Row::Played) left += ms;
            }
        }
        block.title = QStringLiteral("%1 · %2 / %3").arg(cur->groupName.isEmpty() ? TR("Blokk") : cur->groupName).arg(k).arg(n);
        block.left = airLeftText(left);
    } else if (cur) {
        // Blokkon kívül: az előző és a következő fix időpont közötti szakasz.
        QDateTime next, prev;
        for (const Row &r : std::as_const(rows_)) {
            if (!r.fixedAt.isValid() || r.parked) continue;
            if (r.fixedAt > now) {
                if (r.live() && (!next.isValid() || r.fixedAt < next)) next = r.fixedAt;
            } else if (!prev.isValid() || r.fixedAt > prev) {
                prev = r.fixedAt;
            }
        }
        if (next.isValid() && now.secsTo(next) < 3 * 3600) {
            const QDateTime hour = now.addSecs(-(now.time().minute() * 60 + now.time().second()));
            if (!prev.isValid() || prev < hour) prev = hour;
            const qint64 all = std::max<qint64>(1, prev.msecsTo(next));
            block.title = TR("Fix %1").arg(next.toString(QStringLiteral("HH:mm:ss")));
            block.left = airLeftText(now.msecsTo(next));
            block.segments = {{1, std::clamp(double(prev.msecsTo(now)) / all, 0.0, 1.0)}};
        }
    }
    airProgress_->setLines(item, block);
}
