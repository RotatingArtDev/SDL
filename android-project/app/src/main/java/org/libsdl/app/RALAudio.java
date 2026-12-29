package org.libsdl.app;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Build;
import android.util.Log;

/** RAL: Game playback policy for SDL's standalone Android project. */
final class RALAudio {
    private RALAudio() {}

    static AudioTrack createTrack(int sampleRate, int channelConfig, int audioFormat, int bytes) {
        if (Build.VERSION.SDK_INT >= 23) { // AudioTrack.Builder was added in Marshmallow.
            try {
                AudioTrack.Builder builder = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                        .build())
                    .setAudioFormat(new AudioFormat.Builder()
                        .setSampleRate(sampleRate)
                        .setEncoding(audioFormat)
                        .setChannelMask(channelConfig)
                        .build())
                    .setBufferSizeInBytes(bytes)
                    .setTransferMode(AudioTrack.MODE_STREAM);
                if (Build.VERSION.SDK_INT >= 26) {
                    builder.setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY);
                }
                return builder.build();
            } catch (Exception e) {
                Log.w("SDL", "Falling back to legacy AudioTrack", e);
            }
        }
        return new AudioTrack(AudioManager.STREAM_MUSIC, sampleRate, channelConfig, audioFormat, bytes, AudioTrack.MODE_STREAM);
    }
}
