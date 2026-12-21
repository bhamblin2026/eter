#include "net/RemoteSnapshotWindow.h"

#include <cassert>

int main()
{
    remotectl::SnapshotWindow browser, other;
    assert(!browser.contains(0, 100));
    assert(!browser.contains(10, 100));
    browser.issue(10, 100);
    assert(browser.contains(10, 100));
    assert(!other.contains(10, 100)); // A signed state from another paired device is insufficient.
    assert(!browser.contains(10, 99));
    assert(browser.contains(10, 6099));
    assert(!browser.contains(10, 6100));
    assert(browser.consume(10, 500));
    assert(!browser.consume(10, 501));

    for (int i = 11; i <= 28; ++i) browser.issue(i, 1000 + i);
    assert(!browser.contains(12, 1100)); // Bounded history.
    assert(browser.contains(13, 1100));
    browser = {}; // Reconfigure, revoke, change permissions or toggle the local live gate.
    assert(!browser.contains(28, 1100));
}
