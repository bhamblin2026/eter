// Több műfaj egy mezőben: „Pop, Rock”, „Folk; Pop”, „Pop/Rock”. Elválasztó: vessző, pontosvessző, perjel, függőleges vonal.
#pragma once
#include <QHash>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace genres {

// A mező műfajai a beírt alakban, ismétlődés nélkül.
inline QStringList split(const QString &text)
{
    QStringList out;
    QString cur;
    auto take = [&] {
        const QString g = cur.simplified();
        if (!g.isEmpty() && !out.contains(g, Qt::CaseInsensitive)) out << g;
        cur.clear();
    };
    for (const QChar c : text) {
        if (c == QLatin1Char(',') || c == QLatin1Char(';') || c == QLatin1Char('/') || c == QLatin1Char('|')) take();
        else cur += c;
    }
    take();
    return out;
}

// Összehasonlításhoz: kisbetűs műfajok. Az ütemező egy hangtár minden jelöltjénél kéri, ezért szálanként megjegyzi.
inline QStringList keys(const QString &text)
{
    if (text.isEmpty()) return {};
    thread_local QHash<QString, QStringList> cache;
    if (const auto it = cache.constFind(text); it != cache.cend()) return *it;
    if (cache.size() > 20000) cache.clear();
    QStringList out = split(text);
    for (QString &g : out) g = g.toLower();
    cache.insert(text, out);
    return out;
}

// Hány szám jött egymás után ugyanabból a műfajból. Egyetlen közös műfaj is számít: „Pop, Rock” után a „Rock” a második rock.
// A műfaj nélküli szám nem számít bele, és nem is szakítja meg a sorozatot.
class Run {
public:
    int with(const QStringList &k) const          // ennyi lenne a leghosszabb sorozat ezzel a számmal
    {
        int most = k.isEmpty() ? 0 : 1;
        for (const QString &g : k) most = std::max(most, count_.value(g) + 1);
        return most;
    }
    int add(const QStringList &k)                 // hozzáveszi; a leghosszabb sorozat vele
    {
        if (k.isEmpty()) return 0;
        QHash<QString, int> next;
        int most = 0;
        longest_.clear();
        for (const QString &g : k) {
            const int n = count_.value(g) + 1;
            next.insert(g, n);
            if (n > most) {
                most = n;
                longest_ = g;
            }
        }
        count_ = next;
        return most;
    }
    QString longest() const { return longest_; }  // a legutóbb hozzávett szám leghosszabb sorozatának műfaja (kisbetűvel)
    void clear() { count_.clear(); longest_.clear(); }

private:
    QHash<QString, int> count_;
    QString longest_;
};

} // namespace genres
