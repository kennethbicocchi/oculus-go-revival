package org.gorevival.cinema;

import android.graphics.Bitmap;
import android.media.MediaMetadataRetriever;
import android.media.MediaPlayer;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.os.Environment;
import android.os.SystemClock;
import android.util.Log;
import android.view.Surface;
import com.govr.client.PanelText;
import java.io.File;
import java.io.FileInputStream;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/** All playback calls are serialized on the native app thread. */
public final class CinemaActivity extends android.app.NativeActivity {
    static {
        System.loadLibrary("vrapi");
        System.loadLibrary("cinema");
    }

    private File[] movies = new File[0];
    private int milliFps, layoutHint;
    private static final ExecutorService scans = Executors.newSingleThreadExecutor();
    private Future<Integer> preview;
    private long deadline;
    private volatile MediaPlayer player;
    private volatile MediaPlayer prepared;
    private volatile MediaPlayer failed;
    private volatile MediaPlayer completed;

    public static void renderText(String text, int w, int h, ByteBuffer out) {
        PanelText.renderText(text, w, h, out);
    }

    public String[] listMovies() {
        File dir = getExternalFilesDir(Environment.DIRECTORY_MOVIES);
        if (dir == null) return new String[0];
        File[] found = dir.listFiles(file -> {
            String name = file.getName().toLowerCase(Locale.ROOT);
            return file.isFile() && (name.endsWith(".mp4") || name.endsWith(".mkv") ||
                                     name.endsWith(".m4v") || name.endsWith(".webm"));
        });
        if (found == null) return new String[0];
        Arrays.sort(found);
        movies = found;
        String[] names = new String[found.length];
        for (int i = 0; i < names.length; i++)
            names[i] = found[i].getName().replace('\n', ' ').replace('\r', ' ');
        return names;
    }

    // KEY_FRAME_RATE may be an integer, a float or absent. Timestamps also
    // distinguish fractional cadences. Sort PTS to tolerate reordered B frames.
    private static int frameRate(File file) {
        MediaExtractor extractor = new MediaExtractor();
        int hint = 0;
        try (FileInputStream in = new FileInputStream(file)) {
            extractor.setDataSource(in.getFD());
            for (int i = 0; i < extractor.getTrackCount(); i++) {
                MediaFormat f = extractor.getTrackFormat(i);
                String mime = f.getString(MediaFormat.KEY_MIME);
                if (mime == null || !mime.startsWith("video/")) continue;
                if (f.containsKey(MediaFormat.KEY_FRAME_RATE)) {
                    try { hint = Math.round(1000f * f.getFloat(MediaFormat.KEY_FRAME_RATE)); }
                    catch (ClassCastException e) { hint = 1000 * f.getInteger(MediaFormat.KEY_FRAME_RATE); }
                }
                if (hint > 0) return hint;
                extractor.selectTrack(i);
                long[] times = new long[25];
                int n = 0;
                while (n < times.length && extractor.getSampleTime() >= 0) {
                    times[n++] = extractor.getSampleTime();
                    if (!extractor.advance()) break;
                }
                if (n >= 5) {
                    Arrays.sort(times, 0, n);
                    for (int j = 0; j < n - 1; j++) times[j] = times[j + 1] - times[j];
                    Arrays.sort(times, 0, n - 1);
                    long interval = times[(n - 1) / 2];
                    if (interval > 0) return Math.round(1_000_000_000f / interval);
                }
                break;
            }
        } catch (Exception e) {
            Log.w("GoCinema", "Frame rate unavailable", e);
        } finally {
            extractor.release();
        }
        return hint;
    }

    // The extractor and MediaPlayer do not consistently surface stereo metadata
    // on API 25. Only try preview decoding if neither the container nor name helps.
    private static int previewLayout(File file) throws Exception {
        MediaMetadataRetriever r = new MediaMetadataRetriever();
        try (FileInputStream stream = new FileInputStream(file)) {
            r.setDataSource(stream.getFD());
            long durationUs = Long.parseLong(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DURATION)) * 1000;
            if (durationUs <= 0) return StereoLayout.UNKNOWN;
            int[] pixels = new int[StereoLayout.W * StereoLayout.H];
            long[] times = {Math.min(durationUs/8, 12_000_000), Math.min(durationUs/2, 32_000_000)};
            for (long time : times) {
                if (Thread.currentThread().isInterrupted()) break;
                Bitmap frame = r.getFrameAtTime(time, MediaMetadataRetriever.OPTION_CLOSEST_SYNC);
                if (frame == null) continue;
                try {
                    // Downsample in stages to smooth detail before comparing edges.
                    while (frame.getWidth() > StereoLayout.W*2 && frame.getHeight() > StereoLayout.H*2) {
                        Bitmap half = Bitmap.createScaledBitmap(frame, frame.getWidth()/2, frame.getHeight()/2, true);
                        frame.recycle();
                        frame = half;
                    }
                    Bitmap small = Bitmap.createScaledBitmap(frame, StereoLayout.W, StereoLayout.H, true);
                    if (small != frame) frame.recycle();
                    frame = small;
                    frame.getPixels(pixels, 0, StereoLayout.W, 0, 0, StereoLayout.W, StereoLayout.H);
                } finally {
                    frame.recycle();
                }
                for (int i = 0; i < pixels.length; i++) {
                    int rgb = pixels[i];
                    pixels[i] = (((rgb >> 16) & 255) + 2*((rgb >> 8) & 255) + (rgb & 255)) / 4;
                }
                int axis = StereoLayout.classify(pixels);
                if (axis != StereoLayout.UNKNOWN) return axis;
            }
            return StereoLayout.UNKNOWN;
        } finally {
            r.release();
        }
    }

    // Local files only. Use the fd overload so mediaserver doesn't need directory access.
    public boolean prepareMovie(int index) {
        releaseMovie();
        File movie = movies[index];
        milliFps = frameRate(movie);
        layoutHint = StereoLayout.hint(movie);
        if (layoutHint == StereoLayout.UNKNOWN) {
            deadline = SystemClock.elapsedRealtime() + 1500;
            preview = scans.submit(() -> previewLayout(movie));
        }
        player = new MediaPlayer();
        player.setOnPreparedListener(source -> prepared = source);
        player.setOnCompletionListener(source -> completed = source);
        player.setOnErrorListener((source, what, extra) -> {
            Log.e("GoCinema", "MediaPlayer error " + what + "/" + extra);
            failed = source;
            return true;
        });
        try (FileInputStream stream = new FileInputStream(movies[index])) {
            player.setDataSource(stream.getFD());
            player.prepareAsync();
            return true;
        } catch (Exception e) {
            Log.e("GoCinema", "Cannot open movie", e);
        }
        releaseMovie();
        return false;
    }

    public int[] movieSize() {
        if (failed == player) return new int[0];
        if (prepared != player) return null;
        int width = player.getVideoWidth(), height = player.getVideoHeight();
        if (width <= 0 || height <= 0 || width > 4096 || height > 2160) return new int[0];
        if (preview != null) {
            if (!preview.isDone() && SystemClock.elapsedRealtime() < deadline) return null;
            if (preview.isDone()) {
                try { layoutHint = preview.get(); }
                catch (Exception e) { Log.w("GoCinema", "No stereo preview", e); }
                Log.i("GoCinema", "Stereo preview axis=" + layoutHint);
            } else {
                preview.cancel(true);
                Log.i("GoCinema", "Stereo preview timed out");
            }
            preview = null;
        }
        return new int[]{width, height, milliFps, StereoLayout.resolve(layoutHint, width, height)};
    }

    public void attachMovie(Surface surface) {
        player.setSurface(surface);
        player.start();
    }

    public void controlMovie(int action) {
        if (player == null || failed == player) return;
        if (action == 0) {
            if (player.isPlaying()) player.pause();
            else player.start();
        } else if (action == 1) {
            if (player.isPlaying()) player.pause();
        } else {
            player.seekTo(Math.max(0, Math.min(player.getDuration(), player.getCurrentPosition() + action)));
        }
    }

    public int movieStatus() {
        if (player == null) return 0;
        if (failed == player) return -1;
        return completed == player ? 1 : 0;
    }

    public void releaseMovie() {
        if (preview != null) preview.cancel(true);
        preview = null;
        if (player != null) player.release();
        player = failed = prepared = completed = null;
    }
}
