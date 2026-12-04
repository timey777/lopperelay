package com.example.lopperelay_android;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.util.Log;

/**
 * 前台服务：只为保活，不做任何事。
 *
 * 为什么要有它：设备发现靠 native 线程每几秒发一次 UDP 通告。锁屏后系统
 * （尤其 MIUI 的省电）会冻结没有前台组件的进程——应用没被杀，线程也不跑了，
 * 对端就显示离线。挂一个前台服务（常驻通知）让进程不被冻结，通告不停。
 *
 * 组播锁也挪到这里：原来在 MainActivity，onDestroy 一释放手机就收不到
 * 别人的通告。服务持有它的存活期比界面长——用户划掉界面，发现照常工作。
 */
public class LoppeRelayKeepService extends Service {
    private static final String TAG = "LoppeRelayKeep";
    private static final String CHANNEL_ID = "lopperelay_keep";
    private static final int NOTIFICATION_ID = 1;

    private WifiManager.MulticastLock multicastLock;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        startForegroundWithNotification();
        keepMulticastLock();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;   // 被系统杀了就拉起来，在线状态不该因为一次低内存就断
    }

    @Override
    public void onDestroy() {
        if (multicastLock != null && multicastLock.isHeld()) {
            multicastLock.release();
            Log.i(TAG, "MulticastLock released");
        }
        multicastLock = null;
        super.onDestroy();
    }

    private void startForegroundWithNotification() {
        Notification.Builder builder;
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            NotificationChannel channel = new NotificationChannel(
                    CHANNEL_ID, "LoppeRelay 后台在线", NotificationManager.IMPORTANCE_MIN);
            channel.setShowBadge(false);
            nm.createNotificationChannel(channel);
            builder = new Notification.Builder(this, CHANNEL_ID);
        } else {
            builder = new Notification.Builder(this);
            builder.setPriority(Notification.PRIORITY_MIN);
        }
        builder.setSmallIcon(android.R.drawable.stat_notify_sync)
               .setContentTitle("LoppeRelay 在线中")
               .setContentText("局域网设备发现保持运行")
               .setOngoing(true);
        startForeground(NOTIFICATION_ID, builder.build());
        Log.i(TAG, "foreground started");
    }

    private void keepMulticastLock() {
        if (multicastLock != null && multicastLock.isHeld()) return;
        WifiManager wifi = (WifiManager) getApplicationContext()
                .getSystemService(Context.WIFI_SERVICE);
        if (wifi == null) {
            Log.w(TAG, "WifiManager unavailable; discovery may not see peers");
            return;
        }
        multicastLock = wifi.createMulticastLock("LoppeRelayDiscovery");
        multicastLock.setReferenceCounted(true);
        multicastLock.acquire();
        Log.i(TAG, "MulticastLock acquired");
    }
}
