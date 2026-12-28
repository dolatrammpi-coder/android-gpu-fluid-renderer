import Foundation
import ZIPFoundation

struct PrismError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

enum ProjectImport {
    static func open(_ url: URL, renderer: PrismMetalRenderer) throws {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        if url.pathExtension.lowercased() == "zip" {
            let temporary = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            try FileManager.default.createDirectory(at: temporary, withIntermediateDirectories: false)
            defer { try? FileManager.default.removeItem(at: temporary) }
            try unpack(url, into: temporary)
            let root = try projectRoot(temporary)
            try load(root, renderer: renderer)
        } else {
            let info = try url.resourceValues(forKeys: [.isDirectoryKey])
            if info.isDirectory == true { try load(try projectRoot(url), renderer: renderer) }
            else if url.pathExtension.lowercased() == "glb" { try load(url, renderer: renderer) }
            else { throw PrismError("Choose a GLB, Prism project folder, or project ZIP.") }
        }
    }

    private static func load(_ url: URL, renderer: PrismMetalRenderer) throws {
        if let error = renderer.loadScene(url) { throw PrismError(error) }
    }

    private static func projectRoot(_ folder: URL) throws -> URL {
        func hasManifest(_ root: URL) -> Bool {
            ["project.json", "manifest.json"].contains {
                FileManager.default.fileExists(atPath: root.appendingPathComponent($0).path)
            }
        }
        if hasManifest(folder) { return folder }
        let children = try FileManager.default.contentsOfDirectory(at: folder,
            includingPropertiesForKeys: [.isDirectoryKey, .isSymbolicLinkKey], options: [.skipsHiddenFiles])
        let projects = try children.filter {
            let values = try $0.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey])
            return values.isDirectory == true && values.isSymbolicLink != true && hasManifest($0)
        }
        guard projects.count == 1, let project = projects.first else {
            throw PrismError("Expected one project.json or manifest.json at the root or in one enclosing folder.")
        }
        return project
    }

    private static func unpack(_ source: URL, into root: URL) throws {
        let archive = try Archive(url: source, accessMode: .read)
        let fm = FileManager.default
        var bytes: UInt64 = 0
        var files = Set<String>()
        for (index, entry) in archive.enumerated() {
            guard index < 4096 else { throw PrismError("Project ZIP contains too many entries.") }
            let raw = entry.path
            let parts = raw.split(separator: "/", omittingEmptySubsequences: false)
            let components = entry.type == .directory && parts.last?.isEmpty == true ? Array(parts.dropLast()) : parts
            guard !components.isEmpty, components.allSatisfy({ !$0.isEmpty && $0 != "." && $0 != ".." }),
                  !raw.contains("\\"), !raw.contains(":"), !raw.contains("\0"), raw.utf8.count <= 1024,
                  entry.type == .file || entry.type == .directory else {
                throw PrismError("Project ZIP contains an unsupported path or link.")
            }
            if components.first == "__MACOSX" { continue }
            let target = components.reduce(root) { $0.appendingPathComponent(String($1)) }
            if entry.type == .directory {
                try fm.createDirectory(at: target, withIntermediateDirectories: true)
                continue
            }
            let size = UInt64(entry.uncompressedSize)
            guard size <= 450 * 1024 * 1024, bytes + size <= 1024 * 1024 * 1024 else {
                throw PrismError("Extracted project exceeds the iOS import limit.")
            }
            bytes += size
            let key = components.joined(separator: "/").precomposedStringWithCanonicalMapping.lowercased()
            guard files.insert(key).inserted, !fm.fileExists(atPath: target.path) else {
                throw PrismError("Project ZIP contains conflicting paths.")
            }
            try fm.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
            guard fm.createFile(atPath: target.path, contents: nil) else {
                throw PrismError("Cannot create extracted project file.")
            }
            let output = try FileHandle(forWritingTo: target)
            defer { try? output.close() }
            var received: UInt64 = 0
            let crc = try archive.extract(entry) { data in
                received += UInt64(data.count)
                guard received <= size else { throw PrismError("Unexpected extracted file size.") }
                try output.write(contentsOf: data)
            }
            guard received == size, crc == entry.checksum else {
                throw PrismError("A file in the project ZIP is damaged.")
            }
        }
    }
}
