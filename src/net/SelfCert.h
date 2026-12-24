// Saját aláírású HTTPS-tanúsítvány a távoli mikrofon oldalához (RSA-2048, SHA-256). Azért RSA, és azért készül itt, mert a
// Qt a Windows és a macOS saját TLS-ével csak RSA kulcsot tud kiszolgálóként használni, és tanúsítványt nem tud készíteni.
// A véletlen a libsodiumból jön; a TLS-t a rendszer (OpenSSL, Schannel, Secure Transport) végzi.
#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QStringList>

namespace selfcert {

struct Pair {
    QByteArray certPem, keyPem;
    bool ok() const { return !certPem.isEmpty() && !keyPem.isEmpty(); }
};

// names: DNS-nevek és IP-címek vegyesen. Kb. fél-két másodperc: háttérszálon hívandó.
Pair create(const QString &commonName, const QStringList &names, const QDateTime &fromUtc, int days);

} // namespace selfcert
