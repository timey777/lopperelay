package com.example.lopperelay_android;

import android.content.ContentResolver;
import android.content.Context;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * 系统分享接收：把别的 App 经 ACTION_SEND 分享进来的 content:// URI 复制成
 * 应用私有目录下的实体文件，再把路径交给 native（P2P 发送）。
 *
 * 为什么必须复制：content:// URI 往往指向别的 App 的私有空间，Grant 只在本次
 * 分享的短时间内有效；native 的异步发送要能长期读这个文件，只能先落到自己的
 * files/ 下。收件目录 files/LoppeRelay/ 是对外可见的"收到的东西"，分享进来的
 * 待发文件另放 files/ShareInbox/，两者分开，避免混进收件箱被当成别人发来的。
 */
public final class SharedFileInbox {
    private static final String TAG = "LoppeRelayShare";

    private SharedFileInbox() {
    }

    /** 把分享进来的 URI 落盘，返回绝对路径；失败返回 null。 */
    public static String importUri(Context context, Uri uri) {
        if (context == null || uri == null) {
            return null;
        }
        File dir = new File(context.getFilesDir(), "ShareInbox");
        if (!dir.exists() && !dir.mkdirs()) {
            Log.e(TAG, "mkdir ShareInbox failed");
            return null;
        }
        String name = queryName(context, uri);
        if (name == null || name.isEmpty()) {
            name = "shared-file";
        }
        // content:// 名字可能带路径分隔符或 ..，收敛成纯文件名，防目录穿越
        name = sanitize(name);
        File target = uniqueFile(dir, name);

        ContentResolver resolver = context.getContentResolver();
        try (InputStream in = resolver.openInputStream(uri);
             OutputStream out = new FileOutputStream(target)) {
            if (in == null) {
                Log.e(TAG, "openInputStream returned null: " + uri);
                return null;
            }
            byte[] buf = new byte[64 * 1024];
            int n;
            long total = 0;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                total += n;
            }
            if (total == 0) {
                Log.w(TAG, "shared URI has no data: " + uri);
                return null;
            }
            Log.i(TAG, "imported " + total + " bytes -> " + target.getAbsolutePath());
            return target.getAbsolutePath();
        } catch (Exception e) {
            Log.e(TAG, "import failed: " + uri, e);
            return null;
        }
    }

    private static String queryName(Context context, Uri uri) {
        String[] projection = {OpenableColumns.DISPLAY_NAME};
        try (android.database.Cursor cursor =
                     context.getContentResolver().query(uri, projection, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) {
                    return cursor.getString(idx);
                }
            }
        } catch (Exception ignored) {
        }
        // 查询不到就退到 URI 末段
        String last = uri.getLastPathSegment();
        return last;
    }

    private static String sanitize(String name) {
        String s = name.replace('\\', '/');
        int slash = s.lastIndexOf('/');
        if (slash >= 0) {
            s = s.substring(slash + 1);
        }
        s = s.replace("..", "_").trim();
        if (s.isEmpty()) {
            s = "shared-file";
        }
        return s;
    }

    private static File uniqueFile(File dir, String name) {
        File f = new File(dir, name);
        if (!f.exists()) {
            return f;
        }
        int dot = name.lastIndexOf('.');
        String base = dot > 0 ? name.substring(0, dot) : name;
        String ext = dot > 0 ? name.substring(dot) : "";
        for (int i = 1; i < 1000; i++) {
            f = new File(dir, base + "(" + i + ")" + ext);
            if (!f.exists()) {
                return f;
            }
        }
        return new File(dir, base + System.currentTimeMillis() + ext);
    }
}
