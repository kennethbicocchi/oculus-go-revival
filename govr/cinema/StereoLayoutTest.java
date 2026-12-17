package org.gorevival.cinema;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.util.Arrays;
import java.util.Random;

import static org.gorevival.cinema.StereoLayout.*;

public final class StereoLayoutTest {
    private static byte[] box(String type, int header, byte[] contents) throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        DataOutputStream out = new DataOutputStream(bytes);
        out.writeInt(8 + header + contents.length);
        out.writeBytes(type);
        out.write(new byte[header]);
        out.write(contents);
        return bytes.toByteArray();
    }

    private static byte[] mp4(int tag) throws Exception {
        byte[] movie = box("hvc1", 78, box("st3d", 4, new byte[]{(byte) tag}));
        movie = box("stsd", 8, movie);
        movie[15] = 1;
        for (String parent : new String[]{"stbl", "minf", "mdia", "trak", "moov"})
            movie = box(parent, 0, movie);
        return movie;
    }

    private static byte[] mkv(int tag) {
        return new byte[]{
            0x1a,0x45,(byte)0xdf,(byte)0xa3,(byte)0x80, // EBML
            0x18,0x53,(byte)0x80,0x67,(byte)0xff,       // unknown-length segment
            0x16,0x54,(byte)0xae,0x6b,(byte)0x88,       // tracks
            (byte)0xae,(byte)0x86,(byte)0xe0,(byte)0x84,// entry, video
            0x53,(byte)0xb8,(byte)0x81,(byte)tag
        };
    }

    private static int read(byte[] bytes) throws Exception {
        File file = File.createTempFile("movie", ".bin");
        try {
            try (FileOutputStream out = new FileOutputStream(file)) { out.write(bytes); }
            return hint(file);
        } finally {
            file.delete();
        }
    }

    private static void check(int actual, int expected) {
        if (actual != expected) throw new AssertionError("Got " + actual + ", expected " + expected);
    }

    public static void main(String[] args) throws Exception {
        check(fileName("Grogu-T4-HEVC-24-HalfSBS.mp4"), HALF_SBS);
        check(fileName("Bunny-1080p30-FullTB.mp4"), FULL_TB);
        check(fileName("Stereo-FullSBS.mp4"), FULL_SBS);
        check(fileName("Film [H-OU].mkv"), HALF_TB);
        check(fileName("Film (F_SbS).webm"), FULL_SBS);
        check(fileName("Film.hSbS.m4v"), HALF_SBS);
        check(fileName("Film.Side_by_side.mkv"), SBS);
        check(fileName("Film.Top Bottom.m4v"), TB);
        check(fileName("Film.3D.2026.mp4"), UNKNOWN);
        check(fileName("Southbound.mp4"), UNKNOWN);
        check(fileName("ABSBS.mp4"), UNKNOWN);
        check(resolve(UNKNOWN, 3840, 1080), MONO);
        check(resolve(SBS, 1920, 804), HALF_SBS);
        check(resolve(SBS, 3840, 1080), FULL_SBS);
        check(resolve(TB, 1920, 1080), HALF_TB);
        check(resolve(TB, 1920, 2160), FULL_TB);
        check(resolve(HALF_SBS, 3840, 1080), HALF_SBS);
        check(combine(MONO, FULL_SBS), MONO);
        check(combine(TB, FULL_SBS), TB);
        check(combine(REVERSE | SBS, FULL_SBS), REVERSE | FULL_SBS);
        check(resolve(REVERSE | TB, 1920, 2160), REVERSE | FULL_TB);

        check(read(mp4(0)), MONO);
        check(read(mp4(1)), TB);
        check(read(mp4(2)), SBS);
        check(read(mp4(4)), REVERSE | SBS);
        check(read(mp4(3)), UNKNOWN);
        check(read(mkv(1)), SBS);
        check(read(mkv(11)), SBS | REVERSE);
        check(read(mkv(2)), TB | REVERSE);
        check(read(mkv(3)), TB);
        check(read(mkv(0)), MONO);
        check(read(box("mdat", 0, mp4(2))), UNKNOWN);
        check(read(Arrays.copyOf(mp4(2), 72)), UNKNOWN);
        check(read(Arrays.copyOf(mkv(1), 15)), UNKNOWN);
        check(read(new byte[]{0,0,0,1, 'm','o','o','v', -1,-1,-1,-1,-1,-1,-1,-1}), UNKNOWN);

        Random random = new Random(1234);
        int[] luma = new int[W*H];
        check(classify(luma), UNKNOWN);
        for (int i = 0; i < luma.length; ++i) luma[i] = random.nextInt(256);
        check(classify(luma), UNKNOWN);
        int[] vertical = luma.clone();
        System.arraycopy(luma, 0, vertical, W*H/2, W*H/2);
        check(classify(vertical), TB);
        for (int row = 0; row < H; ++row)
            System.arraycopy(luma, row*W, luma, row*W+W/2+1, W/2-1); // one-pixel disparity
        check(classify(luma), SBS);
        System.out.println("Stereo container, name, squeeze, eye order and preview tests passed.");
    }
}
