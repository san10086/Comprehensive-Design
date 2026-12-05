#ifndef EX04_UI_TIMING_H
#define EX04_UI_TIMING_H
#include <QtGlobal>

// Bounded 1 ms histogram; the overflow bucket reports the measured maximum.
struct UiTiming {
    UiTiming() : count(0), total(0), maximum(0) {
        for (int i = 0; i <= 1000; ++i) bins[i] = 0;
    }
    void add(qint64 us) {
        us = qMax(Q_INT64_C(0), us);
        ++count; total += us; maximum = qMax(maximum, us);
        ++bins[int(qMin(Q_INT64_C(1000), (us + 999) / 1000))];
    }
    qint64 p95() const {
        quint64 seen = 0, target = (count * 95 + 99) / 100;
        if (!count) return 0;
        for (int i = 0; i <= 1000; ++i) {
            seen += bins[i];
            if (seen >= target) return i == 1000 ? maximum : i * 1000;
        }
        return maximum;
    }
    quint64 count, bins[1001];
    qint64 total, maximum;
};
#endif
