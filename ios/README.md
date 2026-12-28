# Prism Render for iPhone

The 0.1.0 preview targets iOS 17 and later. Open a self-contained GLB or a compatible Prism project ZIP or folder from Files. The preview and MP4 frames use Metal on the device. **Control** opens playback, resolution, frame rate and export settings. The top bar includes **Fullscreen** and a **Maps** project support summary.

The iOS build reuses Android’s project configuration and glTF animation evaluator. It draws triangle meshes with embedded base color maps, vertex colors, common alpha modes, skinning and up to eight morph targets. It uses the selected glTF clip, model visibility windows and embedded or project camera timelines. Standard, 720p and 1080p sizing and 24/30/60/120 FPS options are available. Video export is H.264 through AVFoundation. Actual size and frame rate support depend on the iPhone encoder.

This is the first iOS port. Android’s water, physics, VFX, full material pipeline, Scene Editor, saved studio layers and MCP controls require separate ports. The native loader checks project settings even when an Android-only effect will not be drawn. GLBs with unsupported required extensions show an import error. Textures and buffers must be embedded in GLB. The project reader limits decoded geometry and textures to 350 MiB per import.

Open `ios/PrismIOS.xcodeproj` in Xcode. The shared PrismIOS scheme runs in an iOS simulator. For a physical iPhone, select your Apple development team in Signing & Capabilities, choose the connected device and run. GitHub Actions builds the simulator app and an unsigned device app. The unsigned app is for verification and needs Apple signing and provisioning before it can be installed on an iPhone.
