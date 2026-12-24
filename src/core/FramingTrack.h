#pragma once

#include "InsetGeometry.h" // inset::Framing
#include "KeyTrack.h"

#include <QList>

// How close a flat main-track clip (ClipItem::flat) is shown and round what
// point of its picture, keyframed over source time: a zoom for a clip there is
// nothing around to look at. Without keys the clip is shown as its fit has it.
struct FramingKey {
    qint64 timeMs = 0; // absolute source-clip milliseconds
    inset::Framing framing;
    keytrack::Ease ease = keytrack::Ease::Linear;

    bool operator==(const FramingKey &) const = default;
};

class FramingTrack {
public:
    const QList<FramingKey> &keys() const { return m_keys; }
    bool isEmpty() const { return m_keys.isEmpty(); }
    // The keys as given, clamped and sorted; a later one of two at the same
    // time wins.
    void setKeys(const QList<FramingKey> &keys)
    {
        m_keys.clear();
        for (FramingKey k : keys) {
            k.framing = k.framing.clamped();
            keytrack::removeTimes(m_keys, {k.timeMs});
            keytrack::upsert(m_keys, k, 0);
        }
    }
    bool removeOutside(qint64 fromMs, qint64 toMs)
    {
        return keytrack::removeOutside(m_keys, fromMs, toMs);
    }
    inset::Framing sample(qint64 sourceMs) const
    {
        const auto b =
            keytrack::bracket(m_keys, sourceMs, [](const FramingKey &x, const FramingKey &y) {
                return x.framing == y.framing;
            });
        return b.lo ? inset::lerp(b.lo->framing, b.hi->framing, b.t) : inset::Framing{};
    }
    bool operator==(const FramingTrack &) const = default;

private:
    QList<FramingKey> m_keys;
};
