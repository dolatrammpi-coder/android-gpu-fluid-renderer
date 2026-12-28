import AVFoundation
import CoreVideo
import Foundation

struct VideoOptions {
    let width: Int
    let height: Int
    let fps: Int
    let seconds: Double
}

final class ExportCancellation: @unchecked Sendable {
    private let lock = NSLock()
    private var stopped = false
    func cancel() {
        lock.lock()
        stopped = true
        lock.unlock()
    }
    var isCancelled: Bool {
        lock.lock()
        defer { lock.unlock() }
        return stopped
    }
}

enum VideoExport {
    static func write(renderer: PrismMetalRenderer, options: VideoOptions, cancellation: ExportCancellation,
                      progress: @escaping (Double) -> Void) async throws -> URL {
        try await withCheckedThrowingContinuation { continuation in
            DispatchQueue.global(qos: .userInitiated).async {
                continuation.resume(with: Result {
                    try run(renderer: renderer, options: options, cancellation: cancellation, progress: progress)
                })
            }
        }
    }

    private static func run(renderer: PrismMetalRenderer, options: VideoOptions, cancellation: ExportCancellation,
                            progress: (Double) -> Void) throws -> URL {
        guard [24, 30, 60, 120].contains(options.fps), options.seconds.isFinite,
              options.seconds > 0, options.seconds <= 7200,
              options.width >= 16, options.height >= 16, options.width <= 4096, options.height <= 4096,
              options.width.isMultiple(of: 2), options.height.isMultiple(of: 2) else {
            throw PrismError("Choose even video dimensions up to 4096 and a supported frame rate.")
        }
        let destination = FileManager.default.temporaryDirectory
            .appendingPathComponent("Prism-\(UUID().uuidString)").appendingPathExtension("mp4")
        let writer = try AVAssetWriter(outputURL: destination, fileType: .mp4)
        var completed = false
        defer {
            renderer.resetExportTarget()
            if !completed {
                if writer.status == .writing { writer.cancelWriting() }
                try? FileManager.default.removeItem(at: destination)
            }
        }
        let width = options.width, height = options.height, fps = options.fps
        let bitrate = max(1_000_000, Int(Double(width * height) * Double(fps) * 0.17))
        let settings: [String: Any] = [
            AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: width, AVVideoHeightKey: height,
            AVVideoCompressionPropertiesKey: [
                AVVideoAverageBitRateKey: bitrate, AVVideoExpectedSourceFrameRateKey: fps
            ],
            AVVideoColorPropertiesKey: [
                AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2
            ]
        ]
        guard writer.canApply(outputSettings: settings, forMediaType: .video) else {
            throw PrismError("This iPhone’s H.264 encoder does not accept the selected format.")
        }
        let input = AVAssetWriterInput(mediaType: .video, outputSettings: settings)
        input.expectsMediaDataInRealTime = false
        let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: input, sourcePixelBufferAttributes: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: width, kCVPixelBufferHeightKey as String: height,
            kCVPixelBufferMetalCompatibilityKey as String: true,
            kCVPixelBufferIOSurfacePropertiesKey as String: [:] as [String: Any]
        ])
        guard writer.canAdd(input) else { throw PrismError("Cannot create the MP4 video track.") }
        writer.add(input)
        guard writer.startWriting() else { throw writer.error ?? PrismError("Cannot start MP4 export.") }
        writer.startSession(atSourceTime: .zero)
        guard let pool = adaptor.pixelBufferPool else { throw PrismError("Cannot allocate video frame buffers.") }

        let total = max(1, Int((options.seconds * Double(fps)).rounded()))
        for frame in 0..<total {
            let deadline = ProcessInfo.processInfo.systemUptime + 30
            while !input.isReadyForMoreMediaData {
                if cancellation.isCancelled { throw CancellationError() }
                guard writer.status == .writing, ProcessInfo.processInfo.systemUptime < deadline else {
                    throw writer.error ?? PrismError("The video encoder stopped accepting frames.")
                }
                Thread.sleep(forTimeInterval: 0.004)
            }
            if cancellation.isCancelled { throw CancellationError() }
            try autoreleasepool {
                var scratch: CVPixelBuffer?
                guard CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &scratch) == kCVReturnSuccess,
                      let pixelBuffer = scratch else { throw PrismError("Cannot allocate the next video frame.") }
                if let error = renderer.renderBuffer(pixelBuffer, seconds: Double(frame) / Double(fps)) {
                    throw PrismError(error)
                }
                let time = CMTime(value: Int64(frame), timescale: Int32(fps))
                guard adaptor.append(pixelBuffer, withPresentationTime: time) else {
                    throw writer.error ?? PrismError("Cannot encode frame \(frame + 1).")
                }
            }
            if frame.isMultiple(of: max(1, fps / 4)) || frame + 1 == total {
                progress(Double(frame + 1) / Double(total))
            }
        }
        if cancellation.isCancelled { throw CancellationError() }
        writer.endSession(atSourceTime: CMTime(value: Int64(total), timescale: Int32(fps)))
        input.markAsFinished()
        let finished = DispatchSemaphore(value: 0)
        writer.finishWriting { finished.signal() }
        guard finished.wait(timeout: .now() + 60) == .success, writer.status == .completed else {
            throw writer.error ?? PrismError("MP4 finalization did not complete.")
        }
        completed = true
        return destination
    }
}
