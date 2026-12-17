package org.gorevival.cinema;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Detect the packing of a local flat movie. No Android dependencies in this file. */
final class StereoLayout {
    // Resolved low bits agree with Layout in layout.h. The high bit signals right eye first.
    static final int UNKNOWN = -1, MONO = 0, HALF_SBS = 1, FULL_SBS = 2, HALF_TB = 3, FULL_TB = 4;
    static final int SBS = 5, TB = 6, REVERSE = 8;
    private static final Pattern TAG = Pattern.compile(
            "(?:^|[^a-z0-9])(?:(half|full|h|f)[ ._-]*)?" +
            "(sbs|tb|ou|side[ ._-]*by[ ._-]*side|top[ ._-]*bottom|over[ ._-]*under)(?=$|[^a-z0-9])");

    static int fileName(String name) {
        Matcher m = TAG.matcher(name.toLowerCase(Locale.ROOT));
        if (!m.find()) return UNKNOWN;
        boolean horizontal = m.group(2).startsWith("s");
        if (m.group(1) == null) return horizontal ? SBS : TB;
        boolean full = m.group(1).startsWith("f");
        return horizontal ? (full ? FULL_SBS : HALF_SBS) : (full ? FULL_TB : HALF_TB);
    }

    static int hint(File file) {
        int metadata = UNKNOWN;
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            metadata = new Container(in).read();
        } catch (IOException ignored) {
            // Missing or damaged metadata must not block normal MediaPlayer playback.
        }
        return combine(metadata, fileName(file.getName()));
    }

    static int combine(int metadata, int name) {
        if (metadata == UNKNOWN) return name;
        // Container specifies the axis and eye order. A matching tag can specify squeeze.
        int axis = metadata & ~REVERSE;
        if ((axis == SBS && (name == HALF_SBS || name == FULL_SBS)) ||
            (axis == TB && (name == HALF_TB || name == FULL_TB)))
            return name | (metadata & REVERSE);
        return metadata;
    }

    static int resolve(int hint, int width, int height) {
        if (hint == UNKNOWN || width <= 0 || height <= 0) return MONO;
        // A bare SBS or TB tag does not describe anamorphic squeeze. Infer it
        // only after choosing an axis. Wide or tall mono movies stay mono.
        if ((hint & ~REVERSE) == SBS)
            return (width > height * 2.7 ? FULL_SBS : HALF_SBS) | (hint & REVERSE);
        if ((hint & ~REVERSE) == TB)
            return (width < height * 1.3 ? FULL_TB : HALF_TB) | (hint & REVERSE);
        return hint;
    }

    // Inspect actual container boundaries. Skip payloads by seeking and cap
    // nesting and header count independently of file length and declared sizes.
    private static final class Container {
        private final RandomAccessFile in;
        private int budget = 512;
        private static final String[] MP4 = {"moov","trak","mdia","minf","stbl","stsd"};
        private static final int[] MKV = {0x18538067, 0x1654AE6B, 0xAE, 0xE0, 0x53B8};

        Container(RandomAccessFile in) { this.in = in; }

        int read() throws IOException {
            boolean ebml = in.readInt() == 0x1a45dfa3;
            in.seek(0);
            return ebml ? mkv(0, in.length()) : mp4(0, in.length());
        }

        private int mp4(int level, long end) throws IOException {
            while (end - in.getFilePointer() >= 8 && --budget >= 0) {
                long start = in.getFilePointer();
                long size = in.readInt() & 0xffffffffL;
                byte[] bytes = new byte[4];
                in.readFully(bytes);
                String type = new String(bytes, java.nio.charset.StandardCharsets.US_ASCII);
                if (size == 1) size = in.readLong();
                else if (size == 0) size = end - start;
                long payload = in.getFilePointer();
                if (size < payload - start || size > end - start) return UNKNOWN;
                long next = start + size;
                if (level == MP4.length + 1) {
                    if ("st3d".equals(type) && next - payload == 5 && in.readInt() == 0) {
                        switch (in.readUnsignedByte()) {
                            case 0: return MONO;
                            case 1: return TB;
                            case 2: return SBS;
                            case 4: return SBS | REVERSE;
                            default: return UNKNOWN;
                        }
                    }
                } else if (level == MP4.length ? visualEntry(type) : type.equals(MP4[level])) {
                    // Skip VisualSampleEntry or the stsd version, flags and entry count.
                    int skip = level == MP4.length ? 78 : type.equals("stsd") ? 8 : 0;
                    if (next - payload >= skip) {
                        in.seek(payload + skip);
                        int found = mp4(level + 1, next);
                        if (found != UNKNOWN) return found;
                    }
                }
                in.seek(next);
            }
            return UNKNOWN;
        }

        private boolean visualEntry(String type) {
            switch (type) {
                case "avc1": case "avc3": case "hvc1": case "hev1": case "mp4v":
                case "vp08": case "vp09": case "av01": case "encv": return true;
                default: return false;
            }
        }

        private long vint(boolean id, long end) throws IOException {
            if (in.getFilePointer() >= end) throw new IOException();
            int first = in.readUnsignedByte();
            int n = Integer.numberOfLeadingZeros(first) - 23;
            if (n > (id ? 4 : 8) || end - in.getFilePointer() < n - 1) throw new IOException();
            long value = id ? first : first & (255 >> n);
            for (int i = 1; i < n; i++) value = (value << 8) | in.readUnsignedByte();
            return !id && value == (1L << (7*n)) - 1 ? -1 : value;
        }

        private int mkv(int level, long end) throws IOException {
            while (in.getFilePointer() < end && --budget >= 0) {
                long id = vint(true, end), size = vint(false, end);
                long payload = in.getFilePointer();
                if (size == -1 && id == MKV[0]) size = end - payload; // streaming segment
                if (size < 0 || size > end - payload) return UNKNOWN;
                long next = payload + size;
                if (id == MKV[level]) {
                    if (level == MKV.length - 1) {
                        if (size < 1 || size > 8) return UNKNOWN;
                        long mode = 0;
                        while (in.getFilePointer() < next) mode = (mode << 8) | in.readUnsignedByte();
                        if (mode == 0) return MONO;
                        if (mode == 1 || mode == 11) return mode == 1 ? SBS : SBS | REVERSE;
                        if (mode == 3 || mode == 2) return mode == 3 ? TB : TB | REVERSE;
                        return UNKNOWN;
                    }
                    int found = mkv(level + 1, next);
                    if (found != UNKNOWN) return found;
                }
                in.seek(next);
            }
            return UNKNOWN;
        }
    }

    // For untagged footage look for matching detail in the two halves.
    // Allow horizontal disparity. Blank bars and fades are weak evidence.
    static final int W = 160, H = 96;
    static int classify(int[] y) {
        boolean horizontal = matches(y, W/2, H, W/2);
        boolean vertical = matches(y, W, H/2, W*H/2);
        if (horizontal == vertical) return UNKNOWN;
        return horizontal ? SBS : TB;
    }

    private static boolean matches(int[] y, int w, int h, int offset) {
        for (int shift = -w/16; shift <= w/16; shift++) {
            int error = 0, detail = 0, edges = 0;
            for (int row = 3; row < h-3; row += 2) {
                for (int col = w/10; col < w-w/10; col += 2) {
                    int a = row*W + col, b = a + offset + shift;
                    int u = y[a+2] - y[a-2], v = y[b+2] - y[b-2];
                    int weight = Math.abs(u) + Math.abs(v);
                    if (weight < 20) continue;
                    error += Math.abs(y[a] - y[b]) + Math.abs(u - v);
                    detail += weight;
                    edges++;
                }
            }
            if (edges > 60 && error * 5 < detail * 2) return true;
        }
        return false;
    }
}
