package org.gorevival.cinema;

import android.media.MediaPlayer;
import android.os.Environment;
import android.util.Log;
import android.view.Surface;
import com.govr.client.PanelText;
import java.io.File;
import java.io.FileInputStream;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.Locale;

/** All playback calls are serialized on the native app thread. */
public final class CinemaActivity extends android.app.NativeActivity {
    static {
        System.loadLibrary("vrapi");
        System.loadLibrary("cinema");
    }

    private File[] movies = new File[0];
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

    // Local files only. Use the fd overload so mediaserver doesn't need directory access.
    public boolean prepareMovie(int index) {
        releaseMovie();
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
        if (width > 0 && height > 0 && width <= 4096 && height <= 2160)
            return new int[]{width, height};
        return new int[0];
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
        if (player != null) player.release();
        player = failed = prepared = completed = null;
    }
}
