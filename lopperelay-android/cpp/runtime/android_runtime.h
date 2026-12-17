#pragma once

#include <android/asset_manager.h>
#include <jni.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace app {

// Android 侧运行时：开/停 GL 上下文、每帧 step、把触摸/按键喂给引擎。
// 界面来源由场景的 setup() 决定（本模板是 assets 里的 .lui；换成磁盘/网络只改场景）。
class AndroidRuntime {
public:
    static AndroidRuntime& Instance();

    void configurePlatform(JNIEnv* env, AAssetManager* assetManager, std::string filesDir);
    void init();
    void onSurfaceCreated();
    void onPause();
    void onResume();
    void resize(int width, int height, float scaleX, float scaleY);
    void step();
    void clearPointerState();
    void onTouch(int pointerId, int action, float x, float y);
    void onScroll(float dx, float dy);
    void onKey(int keyCode, int action, int metaState, int unicodeCodePoint);
    bool isTextInputActive() const;
    bool isTextInputMultiline() const;
    bool handleBackPressed();
    // 系统分享：分享进来的文件已落盘到绝对路径。scene 可能还没建（冷启动），
    // 这里先缓存，等 init() 里 scene 就绪后回到 UI 线程交给它弹"选择接收方"。
    void onSharedFile(std::string path);

    bool startMic();
    void pushMicFrame(const std::int16_t* pcm, std::size_t samples);
    void stopMic();
    void setMicState(bool on);

private:
    AndroidRuntime() = default;
};

}  // namespace app