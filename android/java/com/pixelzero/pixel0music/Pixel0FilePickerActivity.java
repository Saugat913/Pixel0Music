package com.pixelzero.pixel0music;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

public final class Pixel0FilePickerActivity extends Activity {
    private static final int REQ_EXPORT = 4101;
    private static final int REQ_IMPORT = 4102;

    public static native void nativeOnBackupExportDone(boolean ok);
    public static native void nativeOnBackupImportJson(String json);

    private String mExportPath;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Intent src = getIntent();
        String mode = src != null ? src.getStringExtra("mode") : null;
        mExportPath = src != null ? src.getStringExtra("export_path") : null;

        try {
            if ("export".equals(mode)) {
                Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/json");
                intent.putExtra(Intent.EXTRA_TITLE, "pixel0music_backup.json");
                startActivityForResult(intent, REQ_EXPORT);
            } else if ("import".equals(mode)) {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{"application/json", "text/plain", "*/*"});
                startActivityForResult(intent, REQ_IMPORT);
            } else {
                finish();
            }
        } catch (Throwable t) {
            finish();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            if (requestCode == REQ_EXPORT) {
                try { nativeOnBackupExportDone(false); } catch (Throwable ignored) {}
            }
            finish();
            return;
        }
        Uri uri = data.getData();
        if (requestCode == REQ_EXPORT) {
            boolean ok = false;
            try {
                if (mExportPath != null) {
                    File f = new File(mExportPath);
                    if (f.exists()) {
                        try (FileInputStream fis = new FileInputStream(f);
                             OutputStream os = getContentResolver().openOutputStream(uri, "wt")) {
                            if (os != null) {
                                byte[] buf = new byte[8192];
                                int n;
                                while ((n = fis.read(buf)) > 0) {
                                    os.write(buf, 0, n);
                                }
                                os.flush();
                                ok = true;
                            }
                        }
                    }
                }
            } catch (Throwable ignored) {}
            try { nativeOnBackupExportDone(ok); } catch (Throwable ignored) {}
            finish();
        } else if (requestCode == REQ_IMPORT) {
            String json = "";
            try (InputStream is = getContentResolver().openInputStream(uri)) {
                if (is != null) {
                    ByteArrayOutputStream bos = new ByteArrayOutputStream();
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = is.read(buf)) > 0) {
                        bos.write(buf, 0, n);
                    }
                    json = new String(bos.toByteArray(), StandardCharsets.UTF_8);
                }
            } catch (Throwable ignored) {}
            try { nativeOnBackupImportJson(json); } catch (Throwable ignored) {}
            finish();
        } else {
            finish();
        }
    }
}
