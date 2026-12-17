package com.example.lopperelay_android;

import android.content.res.AssetManager;

public final class NativeBridge {
    static {
        // 产物名随 build.lpj 的 output = LoppeRelay，APK 内 so 是 libLoppeRelay.so
        System.loadLibrary("LoppeRelay");
    }

    private NativeBridge() {
    }

    public static native void configurePlatform(AssetManager assetManager, String filesDir);
    public static native void init();
    public static native void onSurfaceCreated();
    public static native void onPause();
    public static native void onResume();
    public static native void resize(int width, int height, float scaleX, float scaleY);
    public static native void step();
    public static native void clearPointerState();
    public static native void onTouch(int pointerId, int action, float x, float y);
    public static native void onScroll(float dx, float dy);
    public static native void onKey(int keyCode, int action, int metaState, int unicodeCodePoint);
    public static native boolean isTextInputActive();
    public static native boolean isTextInputMultiline();
    public static native boolean handleBackPressed();
    /** 系统分享：分享进来的文件已落盘到绝对路径，交给 native 弹"选择接收方"。 */
    public static native void onSharedFile(String path);

    // 麦克风：Java 采集线程把一帧 PCM 推进 native；start/stop 开流关流。
    public static native boolean onMicStart();
    public static native void onMicFrame(short[] pcm);
    public static native void onMicStop();
    /** 采集真正开/关后回传给 native 更新开关外观（在 GL 线程调用）。 */
    public static native void micState(boolean on);
}