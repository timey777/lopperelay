#pragma once

#include <android/asset_manager.h>
#include <jni.h>

#include <string>

namespace app {

void InitializeJavaVm(JavaVM* vm);
JNIEnv* GetJniEnv(bool* didAttach);
void ReleaseJniEnv(bool didAttach);

void ConfigurePlatform(JNIEnv* env, AAssetManager* assetManager, std::string filesDir);
void ExtractAssetsIfNeeded();
const std::string& GetFilesDir();
const std::string& GetExtractedAssetsRoot();

std::string LoadAndroidAssetText(const std::string& assetPath);

void NotifyTextInputState(bool active, bool multiline);
void SetClipboardText(const std::string& text);
std::string GetClipboardText();

// 用系统"打开方式"打开收件目录里的文件（Java 层 openFile；越界路径会被忽略）
void OpenFileWithSystem(const std::string& path);

// 用系统"文件"打开收件目录（Java 层 openFolder；越界路径会被忽略）
void OpenFolderWithSystem(const std::string& path);

}  // namespace app