package com.mateussouza.emuorbit.advance.emulator.wii;

import android.view.Surface;
import java.io.IOException;

final class WiiNative {
    static { System.loadLibrary("emuorbit_wii_session"); }

    private WiiNative() {}

    static native long open(String core, String media, String system, String saves) throws IOException;
    static native boolean surface(long session, Surface surface);
    static native int frame(long session, int buttons, int lx, int ly, int rx, int ry, short[] audio);
    static native boolean picture(long session, boolean fill, int zoom);
    static native boolean state(long session, String path, boolean save) throws IOException;
    static native void reset(long session);
    static native int sampleRate(long session);
    static native double fps(long session);
    static native void close(long session);
}
