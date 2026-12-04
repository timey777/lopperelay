package com.example.lopperelay_android;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;

public class MainActivity extends Activity {
    private static final String TAG = "LoppeRelayMain";

    private LoppeSurfaceView view;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(Bundle.EMPTY);

        LoppePlatform.initialize(this);

        // 前台服务保活 + 组播锁都在服务里持有（存活期比界面长：
        // 划掉界面、锁屏休眠之后，设备发现照常工作）。见 LoppeRelayKeepService。
        Intent keep = new Intent(this, LoppeRelayKeepService.class);
        if (Build.VERSION.SDK_INT >= 26) {
            startForegroundService(keep);
        } else {
            startService(keep);
        }

        // 平台环境（assets 句柄 + files 目录）交给 native；界面由场景 setup() 自己装载。
        // 用应用专属外部目录：收件箱落在 files/LoppeRelay，USB/文件管理也能看到；
        // 外部目录不可用时退回内部 files。
        java.io.File external = getExternalFilesDir(null);
        String filesDir = external != null ? external.getAbsolutePath()
                : getFilesDir().getAbsolutePath();
        NativeBridge.configurePlatform(getAssets(), filesDir);

        view = new LoppeSurfaceView(this);
        setContentView(view);

        // 系统分享（别的 App "分享到 LoppeRelay"）：冷启动时 intent 在 getIntent() 里
        handleShareIntent(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        // app 已在前台时来分享：走 onNewIntent（Activity 被复用，onCreate 不再调用）
        handleShareIntent(intent);
    }

    /** 处理 ACTION_SEND：把 content:// 落盘后交给 native 弹"选择接收方"。 */
    private void handleShareIntent(Intent intent) {
        if (intent == null) return;
        String action = intent.getAction();
        if (!Intent.ACTION_SEND.equals(action)) return;
        Uri uri = intent.getParcelableExtra(Intent.EXTRA_STREAM);
        if (uri == null) return;

        // 复制 URI 是磁盘 IO，别卡主线程；拿到绝对路径后再切回 GL 线程调 native
        new Thread(() -> {
            final String path = SharedFileInbox.importUri(this, uri);
            if (path == null || view == null) return;
            view.queueEvent(() -> NativeBridge.onSharedFile(path));
        }, "share-import").start();
        // 处理完清掉 intent，避免转屏/重建时重复导入同一份
        setIntent(new Intent(this, MainActivity.class));
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();   // 组播锁归服务管，界面销毁不释放
    }

    @Override
    protected void onPause() {
        super.onPause();
        NativeBridge.onPause();
        if (view != null) {
            view.onPause();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        NativeBridge.onResume();
        if (view != null) {
            view.onResume();
        }
    }
}