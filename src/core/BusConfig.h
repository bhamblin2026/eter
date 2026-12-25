// A hangbuszok beállítása (gépenként, QSettings „bus/…”): melyik forrás melyik buszra megy, és hol szólnak a buszok.
// Kikapcsolva minden a csatornánkénti hangkártyák szerint szól, mint eddig.
#pragma once
#include "audio/Engine.h"

#include <QString>

struct BusConfig {
    using E = eter::Engine;
    struct Out {
        bool used = false;                 // PGM és CUE: mindig
        QString device;                    // üres: alapértelmezett kimenet
        double db = 0;
    };
    struct In {
        bool used = false;
        QString device;
        int mode = E::LiveStereo;
    };
    bool on = false;
    Out out[E::BusCount];
    bool send[E::BusSourceCount][E::BusCount] = {};
    In in[2];                              // mikrofon, vonalbemenet

    static BusConfig load();
    static BusConfig defaults();
    void save() const;
    static QString busName(int bus);       // PGM, AUD, AUX, CUE
    static QString sourceName(int src);
};
