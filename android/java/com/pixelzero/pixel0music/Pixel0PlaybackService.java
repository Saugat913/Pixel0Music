package com.pixelzero.pixel0music;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.IBinder;

/**
 * Native OS MediaSession + Persistent Notification MediaStyle Service for Pixel0Music.
 * Integrates directly with Android System Media Controls, Lockscreen, Quick Settings & Bluetooth!
 */
public class Pixel0PlaybackService extends Service {
    public static final String CHANNEL_ID = "pixel0music_media_playback";
    public static final int NOTIF_ID = 1001;
    public static final String EXTRA_TITLE = "title";
    public static final String EXTRA_ARTIST = "artist";
    public static final String EXTRA_ALBUM = "album";
    public static final String EXTRA_ART_PATH = "art_path";
    public static final String EXTRA_DURATION_MS = "duration_ms";
    public static final String EXTRA_POSITION_MS = "position_ms";
    public static final String EXTRA_IS_PLAYING = "is_playing";

    public static final String ACTION_UPDATE = "com.pixelzero.pixel0music.ACTION_UPDATE";
    public static final String ACTION_TOGGLE = "com.pixelzero.pixel0music.ACTION_TOGGLE";
    public static final String ACTION_NEXT   = "com.pixelzero.pixel0music.ACTION_NEXT";
    public static final String ACTION_PREV   = "com.pixelzero.pixel0music.ACTION_PREV";

    // JNI bridge implemented in android_host.cpp (0=toggle, 1=play, 2=pause, 3=next, 4=prev, 5=seek)
    public static native void nativeOnMediaAction(int action, long seekMs);

    private MediaSession mediaSession;
    private String lastTitle = "Pixel0Music";
    private String lastArtist = "";
    private String lastAlbum = "";
    private String lastArtPath = "";
    private Bitmap cachedArt = null;
    private long lastDurationMs = 0;
    private long lastPositionMs = 0;
    private boolean lastPlaying = true;

    public static void startPlayback(Context ctx, String title, String artist) {
        updateMediaSession(ctx, title, artist, "", "", 0, 0, true);
    }

    public static void updateMediaSession(Context ctx, String title, String artist, String album,
                                          String artPath, long durationMs, long positionMs, boolean playing) {
        if (ctx == null) return;
        try {
            Intent i = new Intent(ctx, Pixel0PlaybackService.class);
            i.setAction(ACTION_UPDATE);
            i.putExtra(EXTRA_TITLE, title != null ? title : "Pixel0Music");
            i.putExtra(EXTRA_ARTIST, artist != null ? artist : "");
            i.putExtra(EXTRA_ALBUM, album != null ? album : "");
            i.putExtra(EXTRA_ART_PATH, artPath != null ? artPath : "");
            i.putExtra(EXTRA_DURATION_MS, durationMs);
            i.putExtra(EXTRA_POSITION_MS, positionMs);
            i.putExtra(EXTRA_IS_PLAYING, playing);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                ctx.startForegroundService(i);
            } else {
                ctx.startService(i);
            }
        } catch (Throwable ignored) {}
    }

    public static void stopPlayback(Context ctx) {
        if (ctx == null) return;
        try {
            ctx.stopService(new Intent(ctx, Pixel0PlaybackService.class));
        } catch (Throwable ignored) {}
    }

    @Override
    public void onCreate() {
        super.onCreate();
        ensureChannel();
        mediaSession = new MediaSession(this, "Pixel0MusicSession");
        mediaSession.setFlags(MediaSession.FLAG_HANDLES_MEDIA_BUTTONS | MediaSession.FLAG_HANDLES_TRANSPORT_CONTROLS);
        mediaSession.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() {
                lastPlaying = true;
                publishSessionAndNotification();
                safeNativeAction(1, 0);
            }
            @Override public void onPause() {
                lastPlaying = false;
                publishSessionAndNotification();
                safeNativeAction(2, 0);
            }
            @Override public void onSkipToNext() {
                safeNativeAction(3, 0);
            }
            @Override public void onSkipToPrevious() {
                safeNativeAction(4, 0);
            }
            @Override public void onSeekTo(long pos) {
                lastPositionMs = pos;
                publishSessionAndNotification();
                safeNativeAction(5, pos);
            }
        });
        mediaSession.setActive(true);
    }

    private void safeNativeAction(int action, long seekMs) {
        try {
            nativeOnMediaAction(action, seekMs);
        } catch (Throwable ignored) {}
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : ACTION_UPDATE;
        if (ACTION_TOGGLE.equals(action)) {
            safeNativeAction(0, 0);
            lastPlaying = !lastPlaying;
            publishSessionAndNotification();
            return START_NOT_STICKY;
        } else if (ACTION_NEXT.equals(action)) {
            safeNativeAction(3, 0);
            return START_NOT_STICKY;
        } else if (ACTION_PREV.equals(action)) {
            safeNativeAction(4, 0);
            return START_NOT_STICKY;
        }

        if (intent != null) {
            String t = intent.getStringExtra(EXTRA_TITLE);
            if (t != null && !t.isEmpty()) lastTitle = t;
            String a = intent.getStringExtra(EXTRA_ARTIST);
            if (a != null) lastArtist = a;
            String al = intent.getStringExtra(EXTRA_ALBUM);
            if (al != null) lastAlbum = al;
            String ap = intent.getStringExtra(EXTRA_ART_PATH);
            if (ap != null && (!ap.equals(lastArtPath) || cachedArt == null)) {
                lastArtPath = ap;
                cachedArt = decodeSquareArtwork(ap);
            }
            lastDurationMs = intent.getLongExtra(EXTRA_DURATION_MS, lastDurationMs);
            lastPositionMs = intent.getLongExtra(EXTRA_POSITION_MS, lastPositionMs);
            lastPlaying = intent.getBooleanExtra(EXTRA_IS_PLAYING, lastPlaying);
        }

        publishSessionAndNotification();
        return START_NOT_STICKY;
    }

    private void clearSessionAndNotification() {
        lastPlaying = false;
        if (mediaSession != null) {
            try {
                PlaybackState stopped = new PlaybackState.Builder()
                        .setActions(0)
                        .setState(PlaybackState.STATE_NONE, 0, 0.0f)
                        .build();
                mediaSession.setPlaybackState(stopped);
                mediaSession.setActive(false);
                mediaSession.release();
            } catch (Throwable ignored) {}
            mediaSession = null;
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                stopForeground(Service.STOP_FOREGROUND_REMOVE);
            } else {
                stopForeground(true);
            }
        } catch (Throwable ignored) {}
        try {
            NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm != null) nm.cancel(NOTIF_ID);
        } catch (Throwable ignored) {}
    }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        // User swiped the app away from Recents/Switcher: gracefully stop playback and clear OS Now Playing card!
        safeNativeAction(2, 0);
        clearSessionAndNotification();
        stopSelf();
        super.onTaskRemoved(rootIntent);
    }

    private static Bitmap decodeSquareArtwork(String path) {
        if (path == null || path.isEmpty()) return null;
        try {
            BitmapFactory.Options opts = new BitmapFactory.Options();
            opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
            Bitmap raw = BitmapFactory.decodeFile(path, opts);
            if (raw == null) return null;
            int w = raw.getWidth();
            int h = raw.getHeight();
            if (w <= 0 || h <= 0) return raw;
            int side = Math.min(w, h);
            int x0 = (w - side) / 2;
            int y0 = (h - side) / 2;
            Bitmap cropped = (w != h) ? Bitmap.createBitmap(raw, x0, y0, side, side) : raw;
            if (side > 512) {
                Bitmap scaled = Bitmap.createScaledBitmap(cropped, 512, 512, true);
                if (cropped != raw) cropped.recycle();
                raw.recycle();
                return scaled;
            }
            if (cropped != raw) raw.recycle();
            return cropped;
        } catch (Throwable ignored) {
            return null;
        }
    }

    private PendingIntent makeActionIntent(String action, int reqCode) {
        Intent i = new Intent(this, Pixel0PlaybackService.class);
        i.setAction(action);
        int piFlags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) piFlags |= PendingIntent.FLAG_IMMUTABLE;
        return PendingIntent.getService(this, reqCode, i, piFlags);
    }

    private void publishSessionAndNotification() {
        if (mediaSession != null) {
            MediaMetadata.Builder mb = new MediaMetadata.Builder()
                    .putString(MediaMetadata.METADATA_KEY_TITLE, lastTitle)
                    .putString(MediaMetadata.METADATA_KEY_ARTIST, lastArtist)
                    .putString(MediaMetadata.METADATA_KEY_ALBUM, lastAlbum)
                    .putLong(MediaMetadata.METADATA_KEY_DURATION, lastDurationMs > 0 ? lastDurationMs : 180000L);
            if (cachedArt != null) {
                mb.putBitmap(MediaMetadata.METADATA_KEY_ART, cachedArt);
                mb.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, cachedArt);
                mb.putBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON, cachedArt);
            }
            mediaSession.setMetadata(mb.build());

            long actions = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE |
                    PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_SKIP_TO_NEXT |
                    PlaybackState.ACTION_SKIP_TO_PREVIOUS | PlaybackState.ACTION_SEEK_TO;
            PlaybackState ps = new PlaybackState.Builder()
                    .setActions(actions)
                    .setState(lastPlaying ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED,
                              lastPositionMs, lastPlaying ? 1.0f : 0.0f)
                    .build();
            mediaSession.setPlaybackState(ps);
        }

        Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
        PendingIntent contentPi = null;
        if (launch != null) {
            int piFlags = PendingIntent.FLAG_UPDATE_CURRENT;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) piFlags |= PendingIntent.FLAG_IMMUTABLE;
            contentPi = PendingIntent.getActivity(this, 0, launch, piFlags);
        }

        Notification.Builder nb = (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O)
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);
        nb.setContentTitle(lastTitle)
          .setContentText(lastArtist)
          .setSubText(lastAlbum.isEmpty() ? "Pixel0Music" : lastAlbum)
          .setSmallIcon(lastPlaying ? android.R.drawable.ic_media_play : android.R.drawable.ic_media_pause)
          .setOngoing(lastPlaying)
          .setVisibility(Notification.VISIBILITY_PUBLIC)
          .addAction(android.R.drawable.ic_media_previous, "Previous", makeActionIntent(ACTION_PREV, 1))
          .addAction(lastPlaying ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play,
                     lastPlaying ? "Pause" : "Play", makeActionIntent(ACTION_TOGGLE, 2))
          .addAction(android.R.drawable.ic_media_next, "Next", makeActionIntent(ACTION_NEXT, 3));

        if (cachedArt != null) nb.setLargeIcon(cachedArt);
        if (contentPi != null) nb.setContentIntent(contentPi);
        if (mediaSession != null) {
            nb.setStyle(new Notification.MediaStyle()
                    .setMediaSession(mediaSession.getSessionToken())
                    .setShowActionsInCompactView(0, 1, 2));
        }

        Notification notif = nb.build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        } else {
            startForeground(NOTIF_ID, notif);
        }
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null) {
            nm.notify(NOTIF_ID, notif);
        }
    }

    private void ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm != null && nm.getNotificationChannel(CHANNEL_ID) == null) {
                NotificationChannel ch = new NotificationChannel(
                        CHANNEL_ID, "Pixel0Music Playback", NotificationManager.IMPORTANCE_LOW);
                ch.setDescription("Lockscreen & persistent media playback controls");
                ch.setSound(null, null);
                ch.setLockscreenVisibility(Notification.VISIBILITY_PUBLIC);
                nm.createNotificationChannel(ch);
            }
        }
    }

    @Override
    public void onDestroy() {
        clearSessionAndNotification();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
