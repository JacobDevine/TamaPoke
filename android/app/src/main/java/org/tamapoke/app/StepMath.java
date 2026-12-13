package org.tamapoke.app;

// How many steps one reading of the phone's counter is worth. Pure arithmetic,
// no Android imports, so tools/check_steps_java.sh can drive it with plain javac.
//
// The counter is a running total since the phone booted, so a reading is worth
// "this total minus the last one". The bug this class exists for: a reading that
// came in LOWER than the last was taken as a reboot, and after a reboot the whole
// total is new steps -- so one bad reading credited every step since the phone
// booted as a single day's walk. An S24 twelve days from a reboot showed 67,431
// steps "today", a figure exactly equal to its raw counter, and 1.6 million ever.
//
// Three rules now:
// 1. ONLY THE BOOT COUNT SAYS "REBOOT". A lower reading with the same boot count
//    is a bad or out-of-order reading and is ignored; the last good one stays.
//    Where the boot count cannot be read, a lower reading is a reboot only if
//    its time since boot went back as well.
// 2. A READING OLDER THAN THE LAST ONE IS IGNORED. Each carries its event time
//    (nanoseconds since boot), so a stale reading replayed late is told apart.
// 3. NOBODY WALKS FASTER THAN MAX_PER_SEC. A reading worth more than that over
//    the time since the last one (or since boot, after a reboot) is accepted as
//    the new baseline but credits nothing.
final class StepMath {
    private StepMath() {}

    static final long IGNORE = -1;          // keep the previous reading; credit nothing
    static final long MAX_PER_SEC = 4;      // a sprint is about 3 steps a second
    static final long SLACK = 50;           // timing jitter on short gaps

    // The steps one reading is worth (>= 0, and the reading becomes the new
    // `last`), or IGNORE. `last` < 0 means no reading yet: the baseline, worth 0.
    // A boot count or timestamp <= 0 is unknown.
    static long credit(long last, int lastBoot, long lastTsNs,
                       long counter, int boot, long tsNs) {
        if (counter < 0) return IGNORE;
        if (last < 0) return 0;
        final boolean bootKnown = boot >= 0 && lastBoot >= 0;
        // Without a boot count: lower AND the clock since boot went back too. A
        // lower reading whose clock kept running is the same boot, so bad.
        final boolean clockBack = tsNs <= 0 || lastTsNs <= 0 || tsNs < lastTsNs;
        final boolean rebooted = bootKnown ? boot != lastBoot : (counter < last && clockBack);
        if (rebooted) {
            // tsNs is time since THIS boot, which bounds what could have been walked
            return capped(counter, tsNs);
        }
        if (tsNs > 0 && lastTsNs > 0 && tsNs < lastTsNs) return IGNORE;   // stale
        if (counter < last) return IGNORE;                                // bad reading
        final long delta = counter - last;
        return (tsNs > 0 && lastTsNs > 0) ? capped(delta, tsNs - lastTsNs) : delta;
    }

    // `steps` if it could have been walked in `ns`, else 0 (the reading is
    // still the new baseline). Unknown time: no cap.
    private static long capped(long steps, long ns) {
        if (ns <= 0) return steps;
        final long max = ns / 1_000_000_000L * MAX_PER_SEC + SLACK;
        return steps > max ? 0 : steps;
    }
}
