// Az óraséma két szerkesztője: a nyílás súlyozott kategóriaválasztása (százalékok) és a beszórás szabályai.
#pragma once
#include "db/Database.h"

#include <QPair>
#include <QVector>

class QWidget;

// A nyílás kategóriái százalékokkal. Visszatérés: elfogadta-e. A weights üres, ha csak egy kategória maradt
// (akkor primary az az egy); különben primary az első sor kategóriája.
bool editSlotWeights(QWidget *parent, Database *db, QVector<QPair<int, int>> &weights, int &primary);

// A beszórás szabályai az óraséma szintjén (menti az adatbázisba). Visszatérés: elfogadta-e.
bool editClockInjects(QWidget *parent, Database *db, int clockId);

// Rövid összefoglaló a felirathoz: „40% Holland · 20% Polka …”
QString weightsSummary(Database *db, const QVector<QPair<int, int>> &weights);
