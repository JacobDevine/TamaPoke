package org.tamapoke.app;

// Drives StepMath (android/.../StepMath.java) with the readings that broke the
// phone's step count. Run by tools/check_steps_java.sh.
public final class StepMathCheck {
    static int fails = 0;
    static final long S = 1_000_000_000L;   // a second, in event-time nanoseconds

    static void eq(String what, long got, long want) {
        if (got != want) { fails++; System.out.println("FAIL " + what + ": got " + got + ", want " + want); }
        else System.out.println("ok   " + what);
    }

    public static void main(String[] a) {
        final long I = StepMath.IGNORE;
        final long day12 = 12L * 86400 * S;   // twelve days since boot

        // the ordinary case and the baseline
        eq("first reading is a baseline", StepMath.credit(-1, -1, 0, 67431, 347, day12), 0);
        eq("a walk counts", StepMath.credit(67000, 347, day12, 67431, 347, day12 + 600 * S), 431);
        eq("no steps, no credit", StepMath.credit(67431, 347, day12, 67431, 347, day12 + S), 0);

        // THE BUG: a lower reading on the same boot used to credit the whole counter
        eq("a bad low reading is ignored", StepMath.credit(67431, 347, day12, 0, 347, day12 + 60 * S), I);
        eq("a stale reading is ignored",
           StepMath.credit(67431, 347, day12, 67000, 347, day12 - 300 * S), I);
        // ...and the good reading after it counts only the real steps since the last good one
        eq("after a bad reading, only real steps",
           StepMath.credit(67431, 347, day12, 67500, 347, day12 + 120 * S), 69);

        // a real reboot: the reading is the steps since boot
        eq("a reboot credits steps since boot", StepMath.credit(67431, 347, day12, 120, 348, 600 * S), 120);
        eq("a reboot credits nothing impossible",
           StepMath.credit(67431, 347, day12, 67431, 348, 600 * S), 0);

        // too many steps for the time since the last reading: a new baseline, credited 0
        eq("a jump nobody could walk", StepMath.credit(100, 347, day12, 67431, 347, day12 + 60 * S), 0);
        eq("a real fast walk still counts", StepMath.credit(100, 347, day12, 280, 347, day12 + 60 * S), 180);

        // no boot count on this phone
        eq("no boot count: lower with the clock running is bad",
           StepMath.credit(67431, -1, day12, 10, -1, day12 + 60 * S), I);
        eq("no boot count: lower with the clock reset is a reboot",
           StepMath.credit(67431, -1, day12, 10, -1, 60 * S), 10);

        // an install from before timestamps were kept (no "ts"): uncapped, as before
        eq("no stored timestamp: an ordinary walk", StepMath.credit(67000, 347, 0, 67431, 347, day12), 431);
        eq("no stored timestamp: a low reading is still ignored",
           StepMath.credit(67431, 347, 0, 0, 347, day12), I);

        if (fails > 0) { System.out.println("FAIL StepMath: " + fails); System.exit(1); }
        System.out.println("PASS StepMath");
    }
}
