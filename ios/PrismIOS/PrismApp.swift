import MetalKit
import SwiftUI
import UniformTypeIdentifiers

@main
struct PrismApp: App {
    var body: some Scene {
        WindowGroup { PrismHome().preferredColorScheme(.dark) }
    }
}

struct MetalPreview: UIViewRepresentable {
    let renderer: PrismMetalRenderer
    let time: Double

    func makeUIView(context: Context) -> MTKView {
        let view = MTKView(frame: .zero, device: renderer.device)
        view.colorPixelFormat = .bgra8Unorm
        view.depthStencilPixelFormat = .depth32Float
        view.clearColor = MTLClearColorMake(0.035, 0.047, 0.065, 1)
        view.enableSetNeedsDisplay = true
        view.isPaused = true
        view.delegate = renderer
        return view
    }

    func updateUIView(_ view: MTKView, context: Context) {
        renderer.previewTime = time
        view.setNeedsDisplay()
    }
}

@MainActor
final class Studio: ObservableObject {
    let renderer = PrismMetalRenderer()
    @Published var ready = false
    @Published var busy = false
    @Published var playing = false
    @Published var seconds = 0.0
    @Published var status = "Open a GLB or a Prism project"
    @Published var progress: Double?
    @Published var video: URL?
    @Published var error: String?
    @Published var fps = 30
    @Published var resolution = 0
    private var cancellation: ExportCancellation?
    private var lastTick: Date?

    func updatePlayback(_ now: Date) {
        guard playing, ready, !busy else { lastTick = nil; return }
        if let lastTick {
            let elapsed = min(max(0, now.timeIntervalSince(lastTick)), 0.1)
            seconds = (seconds + elapsed).truncatingRemainder(dividingBy: duration)
        }
        lastTick = now
    }

    var duration: Double { max(0.01, renderer.duration) }
    var sourceAspect: CGFloat { CGFloat(max(1, renderer.outputWidth)) / CGFloat(max(1, renderer.outputHeight)) }

    func open(_ file: URL) {
        guard !busy else { return }
        guard let failure = renderer.startupError else {
            let previousStatus = status
            playing = false
            busy = true
            status = "Loading project…"
            let renderer = renderer
            DispatchQueue.global(qos: .userInitiated).async {
                let result = Result { try ProjectImport.open(file, renderer: renderer) }
                DispatchQueue.main.async {
                    self.busy = false
                    switch result {
                    case .success:
                        self.ready = true
                        self.seconds = 0
                        self.status = renderer.projectName
                        self.resolution = 0
                        self.fps = [24, 30, 60, 120].contains(renderer.outputFPS) ? renderer.outputFPS : 30
                    case .failure(let error):
                        self.status = previousStatus
                        self.error = error.localizedDescription
                    }
                }
            }
            return
        }
        error = failure
    }

    func export() {
        guard ready, !busy else { return }
        let size: (Int, Int)
        let landscape = renderer.outputWidth >= renderer.outputHeight
        switch resolution {
        case 720: size = landscape ? (1280, 720) : (720, 1280)
        case 1080: size = landscape ? (1920, 1080) : (1080, 1920)
        default: size = (renderer.outputWidth, renderer.outputHeight)
        }
        let options = VideoOptions(width: size.0, height: size.1, fps: fps, seconds: duration)
        let token = ExportCancellation()
        cancellation = token
        playing = false
        busy = true
        progress = 0
        status = "Rendering MP4…"
        Task {
            defer { busy = false; progress = nil; cancellation = nil }
            do {
                let output = try await VideoExport.write(renderer: renderer, options: options, cancellation: token) { amount in
                    DispatchQueue.main.async {
                        if self.cancellation === token { self.progress = amount }
                    }
                }
                if let old = video { try? FileManager.default.removeItem(at: old) }
                video = output
                status = "MP4 ready to share"
            } catch is CancellationError {
                status = "Export cancelled"
            } catch {
                status = "Export failed"
                self.error = error.localizedDescription
            }
        }
    }

    func cancelExport() { cancellation?.cancel() }
}

struct PrismHome: View {
    @StateObject private var studio = Studio()
    @State private var importing = false
    @State private var menu = false
    @State private var maps = false
    @State private var fullscreen = false
    private let clock = Timer.publish(every: 1 / 30.0, on: .main, in: .common).autoconnect()

    var body: some View {
        VStack(spacing: 10) {
            HStack {
                Button("Maps") { maps = true }
                Button("Control") { menu = true }
                Spacer()
                Button { fullscreen = true } label: { Label("Fullscreen", systemImage: "arrow.up.left.and.arrow.down.right") }
                    .buttonStyle(.borderedProminent)
                    .tint(.cyan)
                    .foregroundStyle(.black)
                    .disabled(!studio.ready || studio.busy)
            }
            .buttonStyle(.bordered)
            Text(studio.status).font(.subheadline)
                .lineLimit(2)
            GeometryReader { bounds in
                ZStack {
                    Color(red: 0.035, green: 0.047, blue: 0.065)
                    if studio.ready && !studio.busy { preview(in: bounds.size) }
                    else if studio.busy {
                        if let progress = studio.progress {
                            VStack(spacing: 14) {
                                ProgressView(value: progress)
                                Text("\(Int(progress * 100))%")
                                Button("Cancel export", role: .cancel) { studio.cancelExport() }
                            }.padding(24)
                        } else { ProgressView() }
                    } else {
                        Button { importing = true } label: {
                            Label("Open Project", systemImage: "folder")
                        }.buttonStyle(.borderedProminent)
                    }
                }.clipShape(RoundedRectangle(cornerRadius: 14))
            }
            if studio.ready && !studio.busy {
                Slider(value: $studio.seconds, in: 0...studio.duration, onEditingChanged: { if $0 { studio.playing = false } })
                    .accessibilityLabel("Animation time")
            }
            if let video = studio.video, !studio.busy {
                ShareLink(item: video) { Label("Share MP4", systemImage: "square.and.arrow.up") }
            }
        }
        .padding(12)
        .fileImporter(isPresented: $importing, allowedContentTypes: [
            UTType(filenameExtension: "glb") ?? .data, .zip, .folder, .data
        ]) { result in
            switch result {
            case .success(let url): studio.open(url)
            case .failure(let error): studio.error = error.localizedDescription
            }
        }
        .alert("Maps and project support", isPresented: $maps) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(studio.ready ? studio.renderer.summary : "Open a GLB to preview embedded base color textures and animation.")
        }
        .alert("Prism", isPresented: Binding(get: { studio.error != nil }, set: { if !$0 { studio.error = nil } })) {
            Button("OK", role: .cancel) { studio.error = nil }
        } message: { Text(studio.error ?? "") }
        .sheet(isPresented: $menu, onDismiss: {
            if openAfterMenu { openAfterMenu = false; importing = true }
        }) { controlMenu }
        .fullScreenCover(isPresented: $fullscreen) {
            GeometryReader { bounds in
                ZStack(alignment: .topTrailing) {
                    Color.black
                    preview(in: bounds.size)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                    Button { fullscreen = false } label: { Label("Back", systemImage: "xmark") }
                        .buttonStyle(.bordered).padding()
                }
            }
            .statusBarHidden()
        }
        .onReceive(clock) { studio.updatePlayback($0) }
    }

    private func preview(in size: CGSize) -> some View {
        let width = min(size.width, size.height * studio.sourceAspect)
        let height = width / studio.sourceAspect
        return MetalPreview(renderer: studio.renderer, time: studio.seconds).frame(width: width, height: height)
    }

    private var controlMenu: some View {
        NavigationStack {
            Form {
                Button("Open GLB, ZIP or Folder") {
                    openAfterMenu = true
                    menu = false
                }
                .disabled(studio.busy)
                if studio.ready {
                    Button(studio.playing ? "Pause Preview" : "Play Preview") {
                        studio.playing.toggle()
                        menu = false
                    }.disabled(studio.busy)
                    Picker("Resolution", selection: $studio.resolution) {
                        Text("Project").tag(0)
                        Text("720p").tag(720)
                        Text("1080p").tag(1080)
                    }.disabled(studio.busy)
                    Picker("Frame rate", selection: $studio.fps) {
                        ForEach([24, 30, 60, 120], id: \.self) { Text("\($0) FPS").tag($0) }
                    }.disabled(studio.busy)
                    Button("Render MP4 on iPhone") {
                        menu = false
                        studio.export()
                    }.disabled(studio.busy)
                }
            }
            .navigationTitle("Control")
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Done") { menu = false } } }
        }
    }

    @State private var openAfterMenu = false
}
