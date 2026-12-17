#include "platform/android_platform.h"

#include <android/asset_manager_jni.h>
#include <android/log.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "transport/clipboard.h"

namespace app {
namespace {

namespace fs = std::filesystem;

constexpr const char* kLogTag = "LoppeAppPlatform";
constexpr const char* kPlatformClassName = "com/example/lopperelay_android/LoppePlatform";

JavaVM* gJavaVm = nullptr;
jclass gPlatformClass = nullptr;

struct PlatformContext {
    AAssetManager* assetManager = nullptr;
    std::string filesDir;
    std::string extractedAssetsRoot;
    bool assetsExtracted = false;
};

PlatformContext& platformContext() {
    static PlatformContext context;
    return context;
}

std::string jstringToUtf8(JNIEnv* env, jstring value) {
    if (!value) {
        return std::string();
    }
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) {
        return std::string();
    }
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

void ensurePlatformClass(JNIEnv* env) {
    if (!env || gPlatformClass) {
        return;
    }

    jclass localClass = env->FindClass(kPlatformClassName);
    if (!localClass) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "FindClass failed for %s", kPlatformClassName);
        return;
    }

    gPlatformClass = static_cast<jclass>(env->NewGlobalRef(localClass));
    env->DeleteLocalRef(localClass);
}

bool copyAssetTree(AAssetManager* assetManager, const std::string& assetPath, const fs::path& outputRoot) {
    if (!assetManager) {
        return false;
    }

    const char* dirPath = assetPath.empty() ? "" : assetPath.c_str();
    AAssetDir* dir = AAssetManager_openDir(assetManager, dirPath);
    if (!dir) {
        return false;
    }

    std::vector<std::string> children;
    while (const char* name = AAssetDir_getNextFileName(dir)) {
        children.emplace_back(name);
    }
    AAssetDir_close(dir);

    bool copiedAny = false;
    for (const auto& child : children) {
        const std::string childAssetPath = assetPath.empty() ? child : assetPath + "/" + child;
        AAsset* asset = AAssetManager_open(assetManager, childAssetPath.c_str(), AASSET_MODE_STREAMING);
        if (asset) {
            const off_t assetLength = AAsset_getLength(asset);
            std::string content(static_cast<size_t>(assetLength), '\0');
            const int64_t bytesRead = AAsset_read(asset, content.data(), content.size());
            AAsset_close(asset);
            if (bytesRead < 0) {
                continue;
            }

            const fs::path outputPath = outputRoot / fs::path(childAssetPath);
            fs::create_directories(outputPath.parent_path());
            std::ofstream stream(outputPath, std::ios::binary);
            stream.write(content.data(), bytesRead);
            copiedAny = true;
            continue;
        }

        copiedAny = copyAssetTree(assetManager, childAssetPath, outputRoot) || copiedAny;
    }

    return copiedAny;
}

std::string loadAssetTextInternal(const std::string& assetPath) {
    auto& platform = platformContext();
    std::string result;

    if (platform.assetManager) {
        AAsset* asset = AAssetManager_open(platform.assetManager, assetPath.c_str(), AASSET_MODE_BUFFER);
        if (asset) {
            const off_t length = AAsset_getLength(asset);
            result.assign(static_cast<size_t>(length), '\0');
            const int64_t bytesRead = AAsset_read(asset, result.data(), result.size());
            AAsset_close(asset);
            if (bytesRead < 0) {
                result.clear();
            } else {
                result.resize(static_cast<size_t>(bytesRead));
            }
        }
    }

    if (result.empty() && !platform.extractedAssetsRoot.empty()) {
        const fs::path extracted = fs::path(platform.extractedAssetsRoot) / fs::path(assetPath);
        if (fs::exists(extracted)) {
            std::ifstream stream(extracted, std::ios::binary);
            result = std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        }
    }

    return result;
}

}  // namespace

void InitializeJavaVm(JavaVM* vm) {
    gJavaVm = vm;
}

JNIEnv* GetJniEnv(bool* didAttach) {
    if (didAttach) {
        *didAttach = false;
    }
    if (!gJavaVm) {
        return nullptr;
    }

    JNIEnv* env = nullptr;
    const jint status = gJavaVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_OK) {
        return env;
    }
    if (status != JNI_EDETACHED) {
        return nullptr;
    }
    if (gJavaVm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
        return nullptr;
    }
    if (didAttach) {
        *didAttach = true;
    }
    return env;
}

void ReleaseJniEnv(bool didAttach) {
    if (didAttach && gJavaVm) {
        gJavaVm->DetachCurrentThread();
    }
}

void ConfigurePlatform(JNIEnv* env, AAssetManager* assetManager, std::string filesDir) {
    ensurePlatformClass(env);

    auto& platform = platformContext();
    platform.assetManager = assetManager;
    platform.filesDir = std::move(filesDir);
    platform.extractedAssetsRoot = (fs::path(platform.filesDir) / "loppe_assets").string();
    platform.assetsExtracted = false;
}

const std::string& GetFilesDir() {
    return platformContext().filesDir;
}

void ExtractAssetsIfNeeded() {
    auto& platform = platformContext();
    if (platform.assetsExtracted || !platform.assetManager || platform.extractedAssetsRoot.empty()) {
        return;
    }

    try {
        fs::create_directories(platform.extractedAssetsRoot);
        copyAssetTree(platform.assetManager, "", platform.extractedAssetsRoot);
        platform.assetsExtracted = true;
    } catch (const std::exception& ex) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Asset extraction failed: %s", ex.what());
    }
}

const std::string& GetExtractedAssetsRoot() {
    return platformContext().extractedAssetsRoot;
}

std::string LoadAndroidAssetText(const std::string& assetPath) {
    return loadAssetTextInternal(assetPath);
}

void NotifyTextInputState(bool active, bool multiline) {
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env || !gPlatformClass) {
        ReleaseJniEnv(didAttach);
        return;
    }

    const jmethodID method = env->GetStaticMethodID(gPlatformClass, "syncSoftInputState", "(ZZ)V");
    if (method) {
        env->CallStaticVoidMethod(gPlatformClass, method, active ? JNI_TRUE : JNI_FALSE, multiline ? JNI_TRUE : JNI_FALSE);
    }
    ReleaseJniEnv(didAttach);
}

void SetClipboardText(const std::string& text) {
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env || !gPlatformClass) {
        ReleaseJniEnv(didAttach);
        return;
    }

    const jmethodID method = env->GetStaticMethodID(gPlatformClass, "setClipboardText", "(Ljava/lang/String;)V");
    if (!method) {
        ReleaseJniEnv(didAttach);
        return;
    }

    jstring value = env->NewStringUTF(text.c_str());
    env->CallStaticVoidMethod(gPlatformClass, method, value);
    env->DeleteLocalRef(value);
    ReleaseJniEnv(didAttach);
}

std::string GetClipboardText() {
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env || !gPlatformClass) {
        ReleaseJniEnv(didAttach);
        return std::string();
    }

    const jmethodID method = env->GetStaticMethodID(gPlatformClass, "getClipboardText", "()Ljava/lang/String;");
    if (!method) {
        ReleaseJniEnv(didAttach);
        return std::string();
    }

    auto result = static_cast<jstring>(env->CallStaticObjectMethod(gPlatformClass, method));
    std::string text = jstringToUtf8(env, result);
    if (result) {
        env->DeleteLocalRef(result);
    }
    ReleaseJniEnv(didAttach);
    return text;
}

void OpenFileWithSystem(const std::string& path)
{
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env || !gPlatformClass) {
        ReleaseJniEnv(didAttach);
        return;
    }

    const jmethodID method = env->GetStaticMethodID(gPlatformClass, "openFile", "(Ljava/lang/String;)V");
    if (!method) {
        ReleaseJniEnv(didAttach);
        return;
    }

    jstring value = env->NewStringUTF(path.c_str());
    env->CallStaticVoidMethod(gPlatformClass, method, value);
    env->DeleteLocalRef(value);
    ReleaseJniEnv(didAttach);
}

void OpenFolderWithSystem(const std::string& path)
{
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env || !gPlatformClass) {
        ReleaseJniEnv(didAttach);
        return;
    }

    const jmethodID method = env->GetStaticMethodID(gPlatformClass, "openFolder", "(Ljava/lang/String;)V");
    if (!method) {
        ReleaseJniEnv(didAttach);
        return;
    }

    jstring value = env->NewStringUTF(path.c_str());
    env->CallStaticVoidMethod(gPlatformClass, method, value);
    env->DeleteLocalRef(value);
    ReleaseJniEnv(didAttach);
}

// ── 只写不读的剪贴板实现 ──
// 写入：setPrimaryClip 不需要任何权限，对方发来的文字可以直接进系统剪贴板去粘贴。
// 读取：Android 10 起只有前台/输入法能读，后台线程读了也拿不到，而"自动同步"
// 恰恰要在后台轮询，所以 Sequence 恒 0（ClipboardSync 看到 0 就不读、不起轮询），
// Available() 也返回 false —— 意思明确："别指望我读"。
// 手机上要发文字走界面输入框（ClipboardSync::SendText），不依赖这里。
namespace {

class AndroidClipboard : public lopperelay::transport::IClipboard {
public:
    bool Available() const override { return false; }
    std::uint64_t Sequence() override { return 0; }
    bool ReadText(std::string*) override { return false; }
    bool ReadFiles(std::vector<std::string>*) override { return false; }

    bool WriteText(const std::string& text) override
    {
        if (text.empty()) return false;
        SetClipboardText(text);
        return true;
    }
};

}  // namespace

void InstallAndroidClipboard()
{
    lopperelay::transport::SetClipboardFactory([] {
        return std::unique_ptr<lopperelay::transport::IClipboard>(new AndroidClipboard());
    });
}

void RequestMicFromNative(bool on)
{
    bool didAttach = false;
    JNIEnv* env = GetJniEnv(&didAttach);
    if (!env) return;

    jclass activityClass = env->FindClass("com/example/lopperelay_android/MainActivity");
    if (activityClass) {
        const char* method = on ? "requestMic" : "stopMic";
        jmethodID id = env->GetStaticMethodID(activityClass, method, "()V");
        if (id) env->CallStaticVoidMethod(activityClass, id);
        env->DeleteLocalRef(activityClass);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    ReleaseJniEnv(didAttach);
}

}  // namespace app