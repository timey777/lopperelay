package com.example.lopperelay_android;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.view.View;
import android.view.inputmethod.InputMethodManager;

import java.io.File;
import java.lang.ref.WeakReference;

/**
 * 平台侧的小事：剪贴板 + 软键盘（IME）。窗口无标题（见 AndroidManifest 的 Theme），
 * 需要别的原生能力就在这里加静态方法，再从 C++（platform/android_platform.cpp）用 JNI 调。
 */
public final class LoppePlatform {
    /** 系统"文件"（AOSP Files）。收件目录在 Android/data 下，只有它认 primary: 目录 URI。 */
    private static final String FILES_PACKAGE = "com.google.android.documentsui";
    private static final String FILES_ACTIVITY = "com.android.documentsui.files.FilesActivity";

    private static Context appContext;
    private static WeakReference<LoppeSurfaceView> inputViewRef = new WeakReference<>(null);

    private LoppePlatform() {
    }

    public static void initialize(Context context) {
        appContext = context.getApplicationContext();
    }

    public static void registerInputView(LoppeSurfaceView view) {
        inputViewRef = new WeakReference<>(view);
    }

    public static void setClipboardText(String text) {
        if (appContext == null) {
            return;
        }
        ClipboardManager clipboardManager =
                (ClipboardManager) appContext.getSystemService(Context.CLIPBOARD_SERVICE);
        if (clipboardManager == null) {
            return;
        }
        clipboardManager.setPrimaryClip(ClipData.newPlainText("loppe", text));
    }

    public static String getClipboardText() {
        if (appContext == null) {
            return "";
        }
        ClipboardManager clipboardManager =
                (ClipboardManager) appContext.getSystemService(Context.CLIPBOARD_SERVICE);
        if (clipboardManager == null || !clipboardManager.hasPrimaryClip()) {
            return "";
        }
        ClipData clipData = clipboardManager.getPrimaryClip();
        if (clipData == null || clipData.getItemCount() == 0) {
            return "";
        }
        CharSequence text = clipData.getItemAt(0).coerceToText(appContext);
        return text != null ? text.toString() : "";
    }

    /**
     * 用系统"打开方式"打开收件目录里的文件。路径必须是收件根目录
     * （外部私有目录下的 LoppeRelay/）之内——外面的直接忽略，不进 Intent。
     * 收件目录是应用私有目录，其他应用读不到 file:// 路径，所以走
     * LoppeRelayFileProvider 的 content://（目标应用拿临时读权限）。
     */
    public static void openFile(String path) {
        if (appContext == null || path == null || path.isEmpty()) {
            return;
        }
        try {
            File external = appContext.getExternalFilesDir(null);
            if (external == null) {
                external = new File(appContext.getFilesDir(), "..");
            }
            final File root = new File(external, "LoppeRelay").getCanonicalFile();
            final File target = new File(path).getCanonicalFile();
            final String rootPath = root.getPath();
            if (!target.getPath().startsWith(rootPath + File.separator)) {
                return;
            }

            final String relative = target.getPath().substring(rootPath.length() + 1);
            final Uri uri = Uri.parse("content://" + LoppeRelayFileProvider.AUTHORITY + "/inbox/")
                    .buildUpon().appendPath(relative).build();

            final Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(uri, LoppeRelayFileProvider.mimeOf(target.getName()));
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_ACTIVITY_NEW_TASK);
            // 安装器会把 Intent 再转一手（PackageInstaller），只靠 flag 时读权限常在中途丢掉，
            // 表现是"解析包出错/没有权限"。同一 URI 放进 ClipData，授权能跟着一起走。
            intent.setClipData(ClipData.newRawUri("", uri));
            appContext.startActivity(intent);
        } catch (Exception ignored) {
            // 打不开就不打开：别为一次点击把进程带崩
        }
    }

    /**
     * 用系统"文件"打开共享目录（收件目录）。文件落在 Android/data/<包>/files/LoppeRelay 下面，
     * 文件管理器不会自己往这里带路，所以借 ExternalStorageProvider 的 document URI 直接定位：
     *   content://com.android.externalstorage.documents/document/primary%3AAndroid%2Fdata%2F…
     * 只认系统 Files（com.google.android.documentsui）——别的应用也接这个 MIME，点名就不用弹
     * "打开方式"；没有它就退回选择框。路径同样只允许收件根目录之内。
     */
    public static void openFolder(String path) {
        if (appContext == null || path == null || path.isEmpty()) {
            return;
        }
        try {
            File external = appContext.getExternalFilesDir(null);
            if (external == null) {
                return;
            }
            final File root = new File(external, "LoppeRelay").getCanonicalFile();
            final File target = new File(path).getCanonicalFile();
            final String rootPath = root.getPath();
            if (!target.getPath().equals(rootPath)
                    && !target.getPath().startsWith(rootPath + File.separator)) {
                return;
            }

            // document id = 卷名:内部存储之下的相对路径（卷名恒为 primary）
            final String storagePath =
                    Environment.getExternalStorageDirectory().getCanonicalPath();
            final String targetPath = target.getPath();
            if (!targetPath.startsWith(storagePath + File.separator)) {
                return;
            }
            final String relative = targetPath.substring(storagePath.length() + 1);
            final Uri uri = Uri.parse("content://com.android.externalstorage.documents/document/"
                    + Uri.encode("primary:" + relative));

            final Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(uri, DocumentsContract.Document.MIME_TYPE_DIR);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            // 点名组件，不按包名 resolve：FilesActivity 的过滤条件里没有这个 MIME，
            // resolveActivity 会返回 null；退回"打开方式"又会把目录交给网盘/音乐 App。
            // 也不能带 GRANT 标志：URI 是系统 Provider 的，我们无权转授权（否则 SecurityException）。
            intent.setComponent(new ComponentName(FILES_PACKAGE, FILES_ACTIVITY));
            try {
                appContext.startActivity(intent);
            } catch (Exception noComponent) {
                // 个别 ROM 换了包名：退回"打开方式"，让用户自己挑"文件"
                intent.setComponent(null);
                appContext.startActivity(intent);
            }
        } catch (Exception ignored) {
            // 打不开就不打开：别为一次点击把进程带崩
        }
    }

    public static void hideSoftKeyboard(View view) {
        if (appContext == null || view == null) {
            return;
        }
        InputMethodManager imm =
                (InputMethodManager) appContext.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.hideSoftInputFromWindow(view.getWindowToken(), 0);
        }
    }

    // 引擎侧焦点落到输入控件（input/textarea）时由 C++ 调：按需弹/收软键盘。
    public static void syncSoftInputState(boolean active, boolean multiline) {
        final LoppeSurfaceView view = inputViewRef.get();
        if (view == null) {
            return;
        }

        view.post(() -> {
            view.setNativeTextInputState(active, multiline);

            InputMethodManager imm =
                    (InputMethodManager) view.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm == null) {
                return;
            }

            imm.restartInput(view);
            if (active) {
                if (!view.hasFocus()) {
                    view.requestFocus();
                }
                imm.showSoftInput(view, InputMethodManager.SHOW_IMPLICIT);
            } else {
                imm.hideSoftInputFromWindow(view.getWindowToken(), 0);
            }
        });
    }
}
