#include "SelfCert.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <algorithm>
#include <cstdint>
#include <vector>

#include <sodium.h>

namespace selfcert {

namespace {

// ---- Nagy egészek: 32 bites jegyek, a legkisebb helyiértékű elöl ---------------------------------------------------

using Num = std::vector<uint32_t>;

void trim(Num &a)
{
    while (!a.empty() && a.back() == 0) a.pop_back();
}

int cmp(const Num &a, const Num &b)      // trim után
{
    if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
    for (size_t i = a.size(); i-- > 0;)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

Num sub(const Num &a, const Num &b)      // a >= b
{
    Num r = a;
    uint64_t borrow = 0;
    for (size_t i = 0; i < r.size(); ++i) {
        const uint64_t d = uint64_t(r[i]) - (i < b.size() ? b[i] : 0) - borrow;
        r[i] = uint32_t(d);
        borrow = (d >> 32) & 1;
    }
    trim(r);
    return r;
}

Num mul(const Num &a, const Num &b)
{
    Num r(a.size() + b.size(), 0);
    for (size_t i = 0; i < a.size(); ++i) {
        uint64_t c = 0;
        for (size_t j = 0; j < b.size(); ++j) {
            const uint64_t t = uint64_t(a[i]) * b[j] + r[i + j] + c;
            r[i + j] = uint32_t(t);
            c = t >> 32;
        }
        r[i + b.size()] = uint32_t(c);
    }
    trim(r);
    return r;
}

Num mulAdd(const Num &a, uint32_t m, uint32_t add)
{
    Num r;
    uint64_t c = add;
    for (uint32_t x : a) {
        c += uint64_t(x) * m;
        r.push_back(uint32_t(c));
        c >>= 32;
    }
    if (c) r.push_back(uint32_t(c));
    trim(r);
    return r;
}

Num divSmall(const Num &a, uint32_t d, uint32_t *rem = nullptr)
{
    Num q(a.size(), 0);
    uint64_t r = 0;
    for (size_t i = a.size(); i-- > 0;) {
        r = (r << 32) | a[i];
        q[i] = uint32_t(r / d);
        r %= d;
    }
    trim(q);
    if (rem) *rem = uint32_t(r);
    return q;
}

uint32_t modSmall(const Num &a, uint32_t d)
{
    uint64_t r = 0;
    for (size_t i = a.size(); i-- > 0;) r = ((r << 32) | a[i]) % d;
    return uint32_t(r);
}

bool bit(const Num &a, size_t i) { return i / 32 < a.size() && ((a[i / 32] >> (i % 32)) & 1); }
size_t bits(const Num &a)
{
    if (a.empty()) return 0;
    size_t n = (a.size() - 1) * 32;
    for (uint32_t t = a.back(); t; t >>= 1) ++n;
    return n;
}

Num mod(const Num &a, const Num &m)      // bitenként; csak néhányszor kell
{
    Num r;
    for (size_t i = bits(a); i-- > 0;) {
        r = mulAdd(r, 2, bit(a, i) ? 1 : 0);
        if (cmp(r, m) >= 0) r = sub(r, m);
    }
    return r;
}

// Hatványozás Montgomery-szorzással; m páratlan.
Num powMod(const Num &base, const Num &e, const Num &m)
{
    const size_t n = m.size();
    uint32_t inv = 1;
    for (int i = 0; i < 5; ++i) inv *= 2 - m[0] * inv;
    const uint32_t m0 = ~inv + 1;
    auto fit = [n](Num x) { x.resize(n, 0); return x; };
    std::vector<uint32_t> t(n + 2);
    auto mont = [&](const Num &a, const Num &b) {
        std::fill(t.begin(), t.end(), 0);
        for (size_t i = 0; i < n; ++i) {
            uint64_t c = 0;
            for (size_t j = 0; j < n; ++j) {
                c += uint64_t(a[i]) * b[j] + t[j];
                t[j] = uint32_t(c);
                c >>= 32;
            }
            c += t[n];
            t[n] = uint32_t(c);
            t[n + 1] = uint32_t(c >> 32);
            const uint32_t q = t[0] * m0;
            c = (uint64_t(q) * m[0] + t[0]) >> 32;
            for (size_t j = 1; j < n; ++j) {
                c += uint64_t(q) * m[j] + t[j];
                t[j - 1] = uint32_t(c);
                c >>= 32;
            }
            c += t[n];
            t[n - 1] = uint32_t(c);
            t[n] = t[n + 1] + uint32_t(c >> 32);
        }
        Num r(t.begin(), t.begin() + long(n) + 1);
        trim(r);
        if (cmp(r, m) >= 0) r = sub(r, m);
        return fit(r);
    };
    Num one(n * 2 + 1, 0);
    one[n * 2] = 1;
    const Num r2 = fit(mod(one, m));
    Num o{1};
    Num x = mont(fit(mod(base, m)), r2), acc = mont(fit(o), r2);
    for (size_t i = bits(e); i-- > 0;) {
        acc = mont(acc, acc);
        if (bit(e, i)) acc = mont(acc, x);
    }
    Num r = mont(acc, fit(o));
    trim(r);
    return r;
}

const std::vector<uint32_t> &smallPrimes()
{
    static const std::vector<uint32_t> p = [] {
        std::vector<uint32_t> v;
        std::vector<bool> no(8000, false);
        for (uint32_t i = 3; i < 8000; i += 2) {
            if (no[i]) continue;
            v.push_back(i);
            for (uint32_t j = i * i; j < 8000; j += 2 * i) no[j] = true;
        }
        return v;
    }();
    return p;
}

Num randomBits(size_t words)
{
    Num r(words);
    randombytes_buf(r.data(), words * 4);
    return r;
}

bool probablePrime(const Num &p)
{
    const Num one{1}, m1 = sub(p, one);
    size_t s = 0;
    while (!bit(m1, s)) ++s;
    Num d;
    for (size_t i = bits(m1); i-- > s;) d = mulAdd(d, 2, bit(m1, i) ? 1 : 0);
    for (int round = 0; round < 24; ++round) {
        Num a = randomBits(p.size() - 1);
        a[0] |= 2;
        trim(a);
        Num x = powMod(a, d, p);
        if (cmp(x, one) == 0 || cmp(x, m1) == 0) continue;
        bool ok = false;
        for (size_t i = 1; i < s && !ok; ++i) {
            x = mod(mul(x, x), p);
            ok = cmp(x, m1) == 0;
        }
        if (!ok) return false;
    }
    return true;
}

constexpr uint32_t kE = 65537;

Num randomPrime()                        // 1024 bit
{
    for (;;) {
        Num p = randomBits(32);
        p[31] |= 0xC0000000u;            // a szorzat így biztosan 2048 bites
        p[0] |= 1;
        std::vector<uint32_t> rem;
        for (uint32_t q : smallPrimes()) rem.push_back(modSmall(p, q));
        for (uint32_t add = 0; add < 20000; add += 2) {
            bool ok = true;
            for (size_t i = 0; i < rem.size() && ok; ++i) ok = (rem[i] + add) % smallPrimes()[i] != 0;
            if (!ok) continue;
            const Num c = mulAdd(p, 1, add);
            if (c.size() != 32 || modSmall(c, kE) == 1) continue;
            // Egyetlen próba kiszűri a legtöbb összetett számot; a teljes vizsgálat csak utána.
            Num two{2};
            if (cmp(powMod(two, sub(c, Num{1}), c), Num{1}) == 0 && probablePrime(c)) return c;
        }
    }
}

// ---- DER ----------------------------------------------------------------------------------------------------------

QByteArray tlv(int tag, const QByteArray &body)
{
    QByteArray r(1, char(tag));
    const qsizetype n = body.size();
    if (n < 128) r += char(n);
    else if (n < 256) r += char(0x81), r += char(n);
    else r += char(0x82), r += char(n >> 8), r += char(n & 255);
    return r + body;
}

QByteArray bytesOf(const Num &a, qsizetype width = 0)    // nagy helyiérték elöl
{
    QByteArray r;
    for (size_t i = a.size(); i-- > 0;)
        for (int k = 24; k >= 0; k -= 8) r += char((a[i] >> k) & 255);
    qsizetype z = 0;
    while (z < r.size() && r[z] == 0) ++z;
    r = r.mid(z);
    return width > r.size() ? QByteArray(width - r.size(), 0) + r : r;
}

QByteArray integer(QByteArray be)
{
    if (be.isEmpty()) be = QByteArray(1, 0);
    if (uchar(be[0]) & 0x80) be.prepend(char(0));
    return tlv(0x02, be);
}
QByteArray integer(const Num &a) { return integer(bytesOf(a)); }
QByteArray seq(const QByteArray &b) { return tlv(0x30, b); }
QByteArray hexOf(const char *h) { return QByteArray::fromHex(h); }

const char kRsaSha256[] = "06092a864886f70d01010b0500", kRsaKey[] = "06092a864886f70d0101010500";

QByteArray utc(const QDateTime &t)
{
    return t.date().year() < 2050 ? tlv(0x17, t.toString(QStringLiteral("yyMMddHHmmss")).toLatin1() + 'Z')
                                  : tlv(0x18, t.toString(QStringLiteral("yyyyMMddHHmmss")).toLatin1() + 'Z');
}

QByteArray extension(const char *oid, bool critical, const QByteArray &value)
{
    return seq(hexOf(oid) + (critical ? hexOf("0101ff") : QByteArray()) + tlv(0x04, value));
}

QByteArray pem(const char *what, const QByteArray &der)
{
    QByteArray r = QByteArray("-----BEGIN ") + what + "-----\n";
    const QByteArray b = der.toBase64();
    for (qsizetype i = 0; i < b.size(); i += 64) r += b.mid(i, 64) + '\n';
    return r + "-----END " + what + "-----\n";
}

} // namespace

Pair create(const QString &commonName, const QStringList &names, const QDateTime &fromUtc, int days)
{
    if (sodium_init() < 0) return {};
    const Num one{1};
    Num p = randomPrime(), q = randomPrime();
    while (cmp(p, q) == 0) q = randomPrime();
    if (cmp(p, q) < 0) std::swap(p, q);
    const Num n = mul(p, q), p1 = sub(p, one), q1 = sub(q, one), phi = mul(p1, q1);
    // d = (1 + k·phi) / e, ahol k = −phi⁻¹ mod e (e prím: a hatványozással fordítható).
    uint64_t inv = 1, b = modSmall(phi, kE);
    for (uint32_t x = kE - 2; x; x >>= 1) {
        if (x & 1) inv = inv * b % kE;
        b = b * b % kE;
    }
    uint32_t rem = 0;
    const Num d = divSmall(mulAdd(phi, uint32_t(kE - inv), 1), kE, &rem);
    if (rem) return {};
    const Num two{2}, qInv = powMod(q, sub(p, two), p);
    const QByteArray key = seq(integer(Num{}) + integer(n) + integer(Num{kE}) + integer(d) + integer(p) + integer(q) + integer(mod(d, p1))
                               + integer(mod(d, q1)) + integer(qInv));

    QByteArray serial(16, 0);
    randombytes_buf(serial.data(), size_t(serial.size()));
    serial[0] = char((uchar(serial[0]) & 0x3f) | 0x40);
    const QByteArray name = seq(tlv(0x31, seq(hexOf("0603550403") + tlv(0x0c, commonName.left(60).toUtf8()))));
    const QByteArray pub = seq(seq(hexOf(kRsaKey)) + tlv(0x03, QByteArray(1, 0) + seq(integer(n) + integer(Num{kE}))));
    QByteArray san;
    for (const QString &s : names) {
        const QHostAddress a(s);
        if (a.isNull()) {
            const QByteArray h = s.toLatin1();
            if (!h.isEmpty() && !h.contains('?')) san += tlv(0x82, h);
        } else if (a.protocol() == QAbstractSocket::IPv4Protocol) {
            const quint32 v = a.toIPv4Address();
            QByteArray r;
            for (int k = 24; k >= 0; k -= 8) r += char((v >> k) & 255);
            san += tlv(0x87, r);
        } else {
            const Q_IPV6ADDR v = a.toIPv6Address();
            san += tlv(0x87, QByteArray(reinterpret_cast<const char *>(v.c), 16));
        }
    }
    QByteArray ext = extension("0603551d13", true, seq({})) + extension("0603551d0f", true, hexOf("030205a0"))
                     + extension("0603551d25", false, seq(hexOf("06082b06010505070301")));
    if (!san.isEmpty()) ext += extension("0603551d11", false, seq(san));
    const QByteArray tbs = seq(tlv(0xa0, integer(Num{2})) + integer(serial) + seq(hexOf(kRsaSha256)) + name
                               + seq(utc(fromUtc) + utc(fromUtc.addDays(days))) + name + pub + tlv(0xa3, seq(ext)));

    // PKCS#1 v1.5 aláírás.
    const QByteArray info = hexOf("3031300d060960864801650304020105000420") + QCryptographicHash::hash(tbs, QCryptographicHash::Sha256);
    QByteArray em = QByteArray(1, 0) + char(1) + QByteArray(256 - 3 - info.size(), char(0xff)) + char(0) + info;
    Num m(64, 0);
    for (int i = 0; i < 256; ++i) m[size_t(i / 4)] |= uint32_t(uchar(em[255 - i])) << (8 * (i % 4));
    trim(m);
    const Num sig = powMod(m, d, n);
    if (cmp(powMod(sig, Num{kE}, n), m) != 0) return {};             // ellenőrzés: hibás kulcs vagy számolás ne kerüljön ki
    const QByteArray cert = seq(tbs + seq(hexOf(kRsaSha256)) + tlv(0x03, QByteArray(1, 0) + bytesOf(sig, 256)));
    return {pem("CERTIFICATE", cert), pem("RSA PRIVATE KEY", key)};
}

} // namespace selfcert
