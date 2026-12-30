// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
package io.github.gminustwo.replumbed;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.IBinder;
import android.os.PowerManager;

/** While the HD graphics are made: Android then leaves the program and what it has started alone when the player is in another app. */
public class WorkService extends Service {
    private static final String CHANNEL = "work";
    private static final long MOST = 30 * 60 * 1000;            // ms that the processor is kept awake for
    private PowerManager.WakeLock awake;

    static void start(Context context) {
        context.startForegroundService(new Intent(context, WorkService.class));
    }

    static void stop(Context context) {
        context.stopService(new Intent(context, WorkService.class));
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        final NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel(CHANNEL, getString(R.string.work_channel), NotificationManager.IMPORTANCE_LOW));
        final Intent open = new Intent(this, ReplumbedActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        startForeground(1, new Notification.Builder(this, CHANNEL).setSmallIcon(android.R.drawable.stat_sys_download).setContentTitle(getString(R.string.work_title))
            .setProgress(0, 0, true).setOngoing(true).setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE)).build(),
            ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        if (awake == null) {
            awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "replumbed:work");
            awake.acquire(MOST);
        }
        return START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        if (awake != null && awake.isHeld()) awake.release();
        super.onDestroy();
    }

    /** (Android 15: it has been long enough) */
    @Override
    public void onTimeout(int id, int type) {
        stopSelf();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
