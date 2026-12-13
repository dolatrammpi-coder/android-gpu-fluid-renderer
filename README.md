# Android GPU Fluid Renderer (OpenGL ES 3.2 + GLSL ES 3.10 + MediaCodec)

Photorealistic GPU Position Based Fluids (PBF) + 10-Pass Screen-Space Fluid Rendering (SSFR) + PBR glTF 2.0/GLB + Hardware H.264 (`c2.qti.avc.encoder`) renderer optimized for **Qualcomm Adreno 710**.

## Building the APK (No PC Required!)
1. Upload this repository to GitHub (or push to `main`).
2. Open the **Actions** tab → run **Build Android GPU Fluid Renderer APK**.
3. Download `AndroidGPUFluidRenderer-debug-apk` directly on your Android phone and install `app-debug.apk`.

## Rendering `Realistic_Water_Test_5s.zip`
1. Launch **GPU Fluid Renderer** on your phone.
2. Tap **Import Project ZIP** and select `Realistic_Water_Test_5s.zip`.
3. Select **720 x 1280 (Test)**, **30 FPS**, and **MEDIUM (12k / 3k)** preset.
4. Tap **Play / Pause Preview** to inspect, then tap **Start GPU Render (MP4)** to encode the 150-frame vertical video on your Adreno 710 GPU.
