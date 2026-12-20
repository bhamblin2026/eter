#pragma once

#include "sched/BroadcastEvidence.h"
#include <QString>

struct BroadcastReportRow {
    int log = 0, entry = 0, item = 0;
    QString title, source, mode, version, recovery, reason, scheduleBasis;
    qint64 scheduled = 0, started = 0, ended = 0, localDurationMs = -1;
    int encoderEnabled = -1, encoderConnected = -1;
    bool duplicateCompletion = false;
    eter::EventClass classification = eter::EventClass::Unconfirmed;
};
