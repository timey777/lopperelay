package com.example.lopperelay_android;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * 只读文件提供器：把收件目录里的文件以 content:// 暴露给"打开方式"的目标应用。
 *
 * 不用 androidx 的 FileProvider：工程不引 androidx，也没有 res 资源目录
 * （loppe-cli 的 aapt2 link 不带资源目录），这个 Provider 零资源文件即可注册。
 *
 * URI 形如 content://com.example.lopperelay_android.files/inbox/<相对路径>，
 * 只允许解析到收件根目录（外部私有目录下的 LoppeRelay/）之内，越界一律拒绝。
 */
public final class LoppeRelayFileProvider extends ContentProvider {
    public static final String AUTHORITY = "com.example.lopperelay_android.files";
    private static final String SEGMENT_INBOX = "inbox";

    @Override
    public boolean onCreate() {
        return true;
    }

    /** 收件根目录。和 MainActivity 传给 native 的 filesDir/LoppeRelay 是同一个地方。 */
    private File rootDir() {
        File external = getContext().getExternalFilesDir(null);
        if (external == null) {
            external = getContext().getFilesDir();
        }
        return new File(external, "LoppeRelay");
    }

    /** inbox/<相对路径> → 真实文件；路径逃出收件根目录就拒绝。 */
    private File fileFor(Uri uri) throws FileNotFoundException {
        if (uri.getPathSegments().isEmpty()
                || !SEGMENT_INBOX.equals(uri.getPathSegments().get(0))) {
            throw new FileNotFoundException("not an inbox uri");
        }
        try {
            final File root = rootDir().getCanonicalFile();
            final String relative = TextUtils.join("/",
                    uri.getPathSegments().subList(1, uri.getPathSegments().size()));
            if (relative.isEmpty()) {
                throw new FileNotFoundException("empty path");
            }
            final File target = new File(root, relative).getCanonicalFile();
            final String rootPath = root.getPath();
            if (!target.getPath().equals(rootPath)
                    && !target.getPath().startsWith(rootPath + File.separator)) {
                throw new FileNotFoundException("outside inbox");
            }
            return target;
        } catch (IOException ex) {
            throw new FileNotFoundException("resolve failed");
        }
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) {
            throw new FileNotFoundException("read only");
        }
        final File file = fileFor(uri);
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) {
        try {
            return mimeOf(fileFor(uri).getName());
        } catch (FileNotFoundException ex) {
            return null;
        }
    }

    /** 目标应用普遍会查文件名和大小，给全基本列。 */
    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        final String[] columns = projection != null ? projection
                : new String[] { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE };
        final MatrixCursor cursor = new MatrixCursor(columns);
        try {
            final File file = fileFor(uri);
            Object[] row = new Object[columns.length];
            for (int i = 0; i < columns.length; i++) {
                if (OpenableColumns.DISPLAY_NAME.equals(columns[i])) {
                    row[i] = file.getName();
                } else if (OpenableColumns.SIZE.equals(columns[i])) {
                    row[i] = file.length();
                } else if ("mime_type".equals(columns[i])) {
                    row[i] = mimeOf(file.getName());
                } else {
                    row[i] = null;
                }
            }
            cursor.addRow(row);
        } catch (FileNotFoundException ex) {
            // 空结果即可，别抛
        }
        return cursor;
    }

    static String mimeOf(String fileName) {
        final int dot = fileName.lastIndexOf('.');
        if (dot < 0 || dot == fileName.length() - 1) {
            return "application/octet-stream";
        }
        final String ext = fileName.substring(dot + 1).toLowerCase();
        final String mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext);
        return mime != null ? mime : "application/octet-stream";
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
