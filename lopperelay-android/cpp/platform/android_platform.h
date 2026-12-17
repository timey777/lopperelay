#pragma once

#include <android/asset_manager.h>
#include <jni.h>

#include <string>

namespace app {

void InitializeJavaVm(JavaVM* vm);
JNIEnv* GetJniEnv(bool* didAttach);
void RequestMicFromNative(bool on);
void ReleaseJniEnv(bool didAttach);

void ConfigurePlatform(JNIEnv* env, AAssetManager* assetManager, std::string filesDir);
void ExtractAssetsIfNeeded();
const std::string& GetFilesDir();
const std::string& GetExtractedAssetsRoot();

std::string LoadAndroidAssetText(const std::string& assetPath);

void NotifyTextInputState(bool active, bool multiline);
void SetClipboardText(const std::string& text);
std::string GetClipboardText();

// 给 core 换一个"只写不读"的剪贴板实现：安卓写剪贴板不需要权限（对方发来的文字
// 能直接进系统剪贴板去粘贴），但 Android 10 起读剪贴板只给前台/输入法，
// 所以不做自动同步轮询。必须在创建服务（groups_.InitDefault）之前调用。
void InstallAndroidClipboard();

// 用系统"打开方式"打开收件目录里的文件（Java 层 openFile；越界路径会被忽略）
void OpenFileWithSystem(const std::string& path);

// 用系统"文件"打开收件目录（Java 层 openFolder；越界路径会被忽略）
void OpenFolderWithSystem(const std::string& path);

}  // namespace app