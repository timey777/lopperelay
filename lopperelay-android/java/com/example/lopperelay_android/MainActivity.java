package com.example.lopperelay_android;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;

public class MainActivity extends Activity {
    private static final String TAG = "LoppelayMain";

    private LoppeSurfaceView view;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(Bundle.EMPTY);

        LoppePlatform.initialize(this);

        // 前台服务保活 + 组播锁都在服务里持有（存活期比界面长：
        // 划掉界面、锁屏休眠之后，设备发现照常工作）。见 LoppelayKeepService。
        Intent keep = new Intent(this, LoppelayKeepService.class);
        if (Build.VERSION.SDK_INT >= 26) {
            startForegroundService(keep);
        } else {
            startService(keep);
        }

        // 平台环境（assets 句柄 + files 目录）交给 native；界面由场景 setup() 自己装载。
        // 用应用专属外部目录：收件箱落在 files/Loppelay，USB/文件管理也能看到；
        // 外部目录不可用时退回内部 files。
        java.io.File external = getExternalFilesDir(null);
        String filesDir = external != null ? external.getAbsolutePath()
                : getFilesDir().getAbsolutePath();
        NativeBridge.configurePlatform(getAssets(), filesDir);

        view = new LoppeSurfaceView(this);
        setContentView(view);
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