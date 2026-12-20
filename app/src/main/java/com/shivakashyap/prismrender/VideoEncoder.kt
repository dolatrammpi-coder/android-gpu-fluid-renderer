package com.shivakashyap.prismrender

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.media.MediaMuxer
import android.os.Build
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import android.view.Surface

/** Surface input stays on the phone GPU; the selected codec must be hardware. */
class VideoEncoder(
    width: Int,
    height: Int,
    fps: Int,
    bitrate: Int,
    private val outputFd: ParcelFileDescriptor
) : AutoCloseable {
    private var codec: MediaCodec? = null
    private var muxer: MediaMuxer? = null
    private var surface: Surface? = null
    val inputSurface: Surface get() = checkNotNull(surface)
    var codecName: String = ""
        private set
    private var trackIndex = -1
    private var muxerStarted = false
    private var eosSignalled = false
    private var eosReceived = false
    private var closed = false
    private var samplesWritten = 0
    private val bufferInfo = MediaCodec.BufferInfo()

    init {
        try {
            val candidates = hardwareAvcEncoders()
            var lastError: Throwable? = null
            for (info in candidates) {
                var attempt: MediaCodec? = null
                var attemptSurface: Surface? = null
                try {
                    val video = supportedVideoCapabilities(info, width, height, fps) ?: continue
                    val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, width, height).apply {
                        setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
                        setInteger(MediaFormat.KEY_BIT_RATE, bitrate.coerceIn(video.bitrateRange.lower, video.bitrateRange.upper))
                        setInteger(MediaFormat.KEY_FRAME_RATE, fps)
                        setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
                        setInteger(MediaFormat.KEY_COLOR_STANDARD, MediaFormat.COLOR_STANDARD_BT709)
                        setInteger(MediaFormat.KEY_COLOR_TRANSFER, MediaFormat.COLOR_TRANSFER_SDR_VIDEO)
                        setInteger(MediaFormat.KEY_COLOR_RANGE, MediaFormat.COLOR_RANGE_LIMITED)
                    }
                    attempt = MediaCodec.createByCodecName(info.name)
                    attempt.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
                    attemptSurface = attempt.createInputSurface()
                    attempt.start()
                    codec = attempt
                    surface = attemptSurface
                    codecName = info.name
                    break
                } catch (error: Exception) {
                    lastError = error
                    runCatching { attempt?.release() }
                    runCatching { attemptSurface?.release() }
                }
            }
            check(codec != null) { "No hardware H.264 encoder accepts $width × $height at $fps FPS. ${lastError?.message.orEmpty()}" }
            muxer = MediaMuxer(outputFd.fileDescriptor, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
        } catch (error: Throwable) {
            close()
            throw error
        }
    }

    companion object {
        /** Report codec-advertised surface-input rates without allocating an encoder. */
        fun supportedFrameRates(
            width: Int,
            height: Int,
            requestedRates: List<Int> = listOf(24, 30, 60, 120)
        ): List<Int> {
            val encoders = hardwareAvcEncoders()
            return requestedRates.distinct().sorted().filter { fps ->
                fps > 0 && encoders.any { supportedVideoCapabilities(it, width, height, fps) != null }
            }
        }

        private fun hardwareAvcEncoders(): List<MediaCodecInfo> =
            MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos
                .filter { info ->
                    info.isEncoder &&
                        info.supportedTypes.any { it.equals(MediaFormat.MIMETYPE_VIDEO_AVC, true) } &&
                        if (Build.VERSION.SDK_INT >= 29) info.isHardwareAccelerated
                        else !info.name.startsWith("OMX.google.", true) &&
                            !info.name.startsWith("c2.android.", true)
                }
                .sortedBy { if (it.name.equals("c2.qti.avc.encoder", true)) 0 else 1 }

        private fun supportedVideoCapabilities(
            info: MediaCodecInfo,
            width: Int,
            height: Int,
            fps: Int
        ): MediaCodecInfo.VideoCapabilities? = runCatching {
            val caps = info.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC)
            val video = caps.videoCapabilities
            if (caps.colorFormats.contains(MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface) &&
                video.areSizeAndRateSupported(width, height, fps.toDouble())) video else null
        }.getOrNull()
    }

    fun drain(endOfStream: Boolean) {
        check(!closed) { "Encoder is closed" }
        val activeCodec = checkNotNull(codec)
        if (endOfStream && !eosSignalled) {
            activeCodec.signalEndOfInputStream()
            eosSignalled = true
        }
        val deadline = SystemClock.elapsedRealtime() + 30_000
        while (!eosReceived) {
            when (val index = activeCodec.dequeueOutputBuffer(bufferInfo, if (endOfStream) 10_000L else 0L)) {
                MediaCodec.INFO_TRY_AGAIN_LATER -> {
                    if (!endOfStream) return
                    check(SystemClock.elapsedRealtime() < deadline) { "Hardware encoder did not finish within 30 seconds" }
                }
                MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                    check(!muxerStarted) { "Encoder output format changed after MP4 track creation" }
                    trackIndex = checkNotNull(muxer).addTrack(activeCodec.outputFormat)
                    checkNotNull(muxer).start()
                    muxerStarted = true
                }
                else -> if (index >= 0) {
                    try {
                        if (bufferInfo.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0 && bufferInfo.size > 0) {
                            check(muxerStarted) { "Encoder produced a frame before its output format" }
                            val buffer = checkNotNull(activeCodec.getOutputBuffer(index)) { "Encoder output buffer is unavailable" }
                            buffer.position(bufferInfo.offset)
                            buffer.limit(bufferInfo.offset + bufferInfo.size)
                            checkNotNull(muxer).writeSampleData(trackIndex, buffer, bufferInfo)
                            samplesWritten++
                        }
                        eosReceived = bufferInfo.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                    } finally { activeCodec.releaseOutputBuffer(index, false) }
                }
            }
        }
    }

    /** Completion is reported only after EOS and successful MP4 finalization. */
    fun finish() {
        if (closed) return
        try {
            drain(true)
            check(muxerStarted && samplesWritten > 0) { "The hardware encoder produced no video frames" }
            checkNotNull(muxer).stop()
            muxerStarted = false
        } finally { close() }
    }

    override fun close() {
        if (closed) return
        closed = true
        runCatching { codec?.stop() }
        runCatching { codec?.release() }
        runCatching { surface?.release() }
        runCatching { if (muxerStarted) muxer?.stop() }
        runCatching { muxer?.release() }
        runCatching { outputFd.close() }
        codec = null
        muxer = null
        surface = null
        muxerStarted = false
    }
}
