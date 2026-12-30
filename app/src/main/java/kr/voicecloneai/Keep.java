package kr.voicecloneai;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

/** 오래 걸리는 작업을 하는 동안, 화면을 끄거나 다른 앱을 써도 휴대폰이 작업을 멈추지 않게 붙잡는다. 메인 스레드에서만 쓴다. */
public final class Keep extends Service {
    private static boolean want;
    private static Keep self;
    private static String what = "";
    private PowerManager.WakeLock lock;

    static void start(Context c, String doing) {
        want = true;
        what = doing;
        try {
            c.startForegroundService(new Intent(c, Keep.class));
        } catch (RuntimeException e) {
            want = false;   // 앱이 뒤에 있으면 시작할 수 없다. 작업 자체는 그대로 한다
        }
    }

    static void stop() {
        want = false;
        if (self != null) self.stopSelf();   // 아직 뜨는 중이면 onStartCommand가 보고 끝낸다
    }

    @Override
    public void onCreate() {
        super.onCreate();
        self = this;
        lock = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "VoiceCloneAI:work");
        lock.setReferenceCounted(false);
    }

    @Override
    public int onStartCommand(Intent in, int flags, int id) {
        NotificationManager m = getSystemService(NotificationManager.class);
        m.createNotificationChannel(new NotificationChannel("work", "작업 중", NotificationManager.IMPORTANCE_LOW));
        Notification n = new Notification.Builder(this, "work").setSmallIcon(android.R.drawable.stat_sys_download)
                .setContentTitle("음성 작업을 하고 있어요").setContentText(what).setOngoing(true)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE)).build();
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            else startForeground(1, n);
            lock.acquire(6 * 3600_000L);
        } catch (RuntimeException e) {
            want = false;
        }
        if (!want) stopSelf();
        return START_NOT_STICKY;
    }

    /** 안드로이드 15부터는 하루 6시간까지만 허락한다(그보다 낮은 판에는 없는 함수). */
    @SuppressWarnings("unused")
    public void onTimeout(int id, int type) {
        stopSelf();
    }

    @Override
    public void onDestroy() {
        if (lock.isHeld()) lock.release();
        self = null;
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent in) {
        return null;
    }
}
