package com.example.lopperelay_android;

import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.util.Log;

/**
 * 手机麦克风采集：8 kHz / 单声道 / 16 bit PCM，每 20 ms 一帧推给 native。
 * 默认不采集——只有用户点了开关才开，避免一直耗电。
 * 采集线程阻塞在 AudioRecord.read 上；停止时先把 running 置 false 再 release，
 * 让阻塞的 read 返回错误码后自然退出。
 */
public final class MicCapture {
    private static final String TAG = "LoppeMic";

    private static final int SAMPLE_RATE = 8000;
    private static final int FRAME_SAMPLES = 160;   // 20 ms @ 8 kHz

    private static volatile MicCapture instance;

    private volatile boolean running = false;
    private Thread thread;
    private AudioRecord record;

    private MicCapture() {
    }

    public static MicCapture get() {
        if (instance == null) {
            synchronized (MicCapture.class) {
                if (instance == null) instance = new MicCapture();
            }
        }
        return instance;
    }

    public boolean isRunning() {
        return running;
    }

    /** 返回是否成功启动。调用前应已确保有 RECORD_AUDIO 权限。 */
    public boolean start() {
        if (running) return true;

        final int minBuf = AudioRecord.getMinBufferSize(
                SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        if (minBuf <= 0) {
            Log.e(TAG, "getMinBufferSize failed: " + minBuf);
            return false;
        }
        final int bufSize = Math.max(minBuf, FRAME_SAMPLES * 2 * 4);
        try {
            record = new AudioRecord(MediaRecorder.AudioSource.MIC, SAMPLE_RATE,
                    AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, bufSize);
        } catch (SecurityException e) {
            Log.e(TAG, "AudioRecord needs RECORD_AUDIO", e);
            record = null;
            return false;
        }
        if (record.getState() != AudioRecord.STATE_INITIALIZED) {
            Log.e(TAG, "AudioRecord not initialized");
            record.release();
            record = null;
            return false;
        }

        if (!NativeBridge.onMicStart()) {
            Log.e(TAG, "native onMicStart failed (no group / no bridge)");
            record.release();
            record = null;
            return false;
        }

        running = true;
        record.startRecording();
        thread = new Thread(this::loop, "LoppeMicCapture");
        thread.start();
        NativeBridge.micState(true);
        Log.i(TAG, "mic started");
        return true;
    }

    public void stop() {
        if (!running) return;
        running = false;
        if (record != null) record.stop();
        NativeBridge.onMicStop();
        NativeBridge.micState(false);
        Log.i(TAG, "mic stopped");
    }

    private void loop() {
        final short[] frame = new short[FRAME_SAMPLES];
        while (running && record != null) {
            int read = record.read(frame, 0, FRAME_SAMPLES, AudioRecord.READ_BLOCKING);
            if (read <= 0) {
                if (read < 0) Log.w(TAG, "AudioRecord.read error: " + read);
                break;
            }
            if (!running) break;
            NativeBridge.onMicFrame(frame);
        }
        AudioRecord local = record;
        if (local != null) {
            local.stop();
            local.release();
        }
        record = null;
        if (running) {
            running = false;
            NativeBridge.onMicStop();
            NativeBridge.micState(false);
        }
    }
}
